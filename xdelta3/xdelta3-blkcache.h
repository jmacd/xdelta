/* xdelta3 - delta compression tools and library
   Copyright 2016 Joshua MacDonald

   Licensed under the Apache License, Version 2.0 (the "License");
   you may not use this file except in compliance with the License.
   You may obtain a copy of the License at

   http://www.apache.org/licenses/LICENSE-2.0

   Unless required by applicable law or agreed to in writing, software
   distributed under the License is distributed on an "AS IS" BASIS,
   WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
   See the License for the specific language governing permissions and
   limitations under the License.
*/

#include "xdelta3-internal.h"

typedef struct _main_blklru main_blklru;
typedef struct _main_blklru_list main_blklru_list;

#define XD3_INVALID_OFFSET XOFF_T_MAX

struct _main_blklru_list {
  main_blklru_list *next;
  main_blklru_list *prev;
};

struct _main_blklru {
  uint8_t *blk;
  xoff_t blkno;
  usize_t size;
  main_blklru_list link;
  main_blklru *hnext; /* next in its lru_hash bucket */
};

XD3_MAKELIST(main_blklru_list, main_blklru, link);

static usize_t lru_size = 0;
static main_blklru *lru = NULL; /* array of lru_size elts */
static main_blklru_list lru_list;
static main_blklru **lru_hash = NULL; /* blocks by blkno & lru_hash_mask */
static usize_t lru_hash_mask = 0;
static int do_src_fifo = 0; /* set to avoid lru */

static int lru_hits = 0;
static int lru_misses = 0;
static int lru_filled = 0;

static void main_lru_reset(void) {
  lru_size = 0;
  lru = NULL;
  lru_hash = NULL;
  lru_hash_mask = 0;
  do_src_fifo = 0;
  lru_hits = 0;
  lru_misses = 0;
  lru_filled = 0;
}

static void main_lru_cleanup(void) {
  if (lru != NULL) {
    main_buffree(lru[0].blk);
  }

  main_free(lru);
  lru = NULL;
  main_free(lru_hash);
  lru_hash = NULL;

  lru_hits = 0;
  lru_misses = 0;
  lru_filled = 0;
}

/* Moves a block to the lru_hash bucket of its new blkno */
static void main_lru_set_blkno(main_blklru *blru, xoff_t blkno) {
  main_blklru **p;

  if (blru->blkno != XD3_INVALID_OFFSET) {
    for (p = &lru_hash[blru->blkno & lru_hash_mask]; *p != blru;
         p = &(*p)->hnext) {
      XD3_ASSERT(*p != NULL);
    }
    *p = blru->hnext;
  }

  blru->blkno = blkno;
  blru->hnext = NULL;

  if (blkno != XD3_INVALID_OFFSET) {
    p = &lru_hash[blkno & lru_hash_mask];
    blru->hnext = *p;
    *p = blru;
  }
}

static int main_init_source_cache(xd3_stream *stream, xd3_cmd cmd,
                                  main_file *sfile, xd3_source *source,
                                  xoff_t source_size) {
  int ret = 0;
  usize_t i;
  usize_t source_window_size;
  usize_t nblks;
  size_t source_window_alloc;
  usize_t blksize;

  XD3_ASSERT(lru == NULL);
  XD3_ASSERT(stream->src == NULL);
  XD3_ASSERT(option_srcwinsz >= XD3_MINSRCWINSZ);

  /* TODO: this code needs refactoring into FIFO, LRU, FAKE.  Yuck!
   * This is simplified from 3.0z which had issues with sizing the
   * source buffer memory allocation and the source blocksize. */

  /* LRU-specific */
  main_blklru_list_init(&lru_list);

#if XD3_ARMOR
  if (cmd == CMD_ENCODE && !option_no_armor && !sfile->size_known) {
    XPR(NT "armor requires a seekable source: %s\n", sfile->filename);
    return XD3_INVALID_INPUT;
  }
#endif

  /* Clamp the source window to the known source size.  A large -B on a small
   * source would otherwise reserve the full (rounded-up) window up front --
   * e.g. an 8 GiB buffer for a 100 KB file -- wasting memory and risking
   * out-of-memory failures.  Only shrink, never below XD3_MINSRCWINSZ, and only
   * when the size is known; non-seekable sources keep the full window because
   * they need it.  For an externally compressed source the known size is the
   * compressed length, so the window is bounded by that length; this stays
   * correct because the logical content is read through the block cache. */
  if (sfile->size_known && source_size < option_srcwinsz) {
    option_srcwinsz = xd3_max((xoff_t)XD3_MINSRCWINSZ, source_size);
  }

  /* Note: The API requires a power-of-two blocksize and srcwinsz
   * (-B).  The logic here will use a single block if the entire file
   * is known to fit into srcwinsz. */
  option_srcwinsz = xd3_xoff_roundup(option_srcwinsz);
  if ((ret = xd3_to_usize(option_srcwinsz, &source_window_size)) != 0 ||
      (ret = xd3_to_size(option_srcwinsz, &source_window_alloc)) != 0) {
    XPR(NT "source window is too large for this build\n");
    return ret;
  }

  /* Reserve descriptors for a split window. Only one is active until the
   * preload shows we need to split. Keep the encoder's historical block
   * size for match lookahead and compatibility with streaming decoders. */
  nblks = ENCODER_SRC_BUFS;
  if (cmd == CMD_DECODE) {
    nblks = source_window_size / MIN_SRC_BLKSZ;
    nblks = xd3_max(ENCODER_SRC_BUFS, xd3_min(nblks, MAX_SRC_BUFS));
  }

  if ((lru = (main_blklru *)main_malloc(nblks * sizeof(main_blklru))) == NULL) {
    ret = ENOMEM;
    return ret;
  }

  memset(lru, 0, sizeof(lru[0]) * nblks);

  if ((lru_hash = (main_blklru **)main_malloc(nblks * sizeof(main_blklru *))) ==
      NULL) {
    ret = ENOMEM;
    return ret;
  }

  memset(lru_hash, 0, sizeof(lru_hash[0]) * nblks);
  lru_hash_mask = nblks - 1;

  for (i = 0; i < nblks; i += 1) {
    lru[i].blkno = XD3_INVALID_OFFSET;
  }

  /* Allocate the entire buffer. */
  if ((lru[0].blk = (uint8_t *)main_bufalloc(source_window_alloc)) == NULL) {
    ret = ENOMEM;
    return ret;
  }

  /* Main calls main_getblk_func() once before xd3_set_source().  This
   * is the point at which external decompression may begin.  Set the
   * system for a single block. */
  lru_size = 1;
  blksize = source_window_size;
  main_blklru_list_push_back(&lru_list, &lru[0]);
  XD3_ASSERT(blksize != 0);

  /* Initialize xd3_source. */
  source->blksize = blksize;
  source->name = sfile->filename;
  source->ioh = sfile;
  source->curblkno = XD3_INVALID_OFFSET;
  source->curblk = NULL;
  source->max_winsize = option_srcwinsz;

  if ((ret = main_getblk_func(stream, source, 0)) != 0) {
    XPR(NT "error reading source: %s: %s\n", sfile->filename,
        xd3_mainerror(ret));
    return ret;
  }

  /* Starting external decompression can clear size_known during the read. */
  if (sfile->size_known) {
    xoff_t expected = xd3_min(source_size, option_srcwinsz);
    if (source->onblk < expected) {
      XPR(NT "short source preload: %s: expected %" XD3_Q
             "u bytes, read %" XD3_W "u\n",
          sfile->filename, expected, source->onblk);
      return XD3_INVALID_INPUT;
    }
  } else if (source->onblk < blksize) {
    source_size = source->onblk;
    source->onlastblk = source->onblk;
    sfile->size_known = 1;
  }

  /* Reuse the preloaded bytes as the first nblks cache entries. */
  if (!sfile->size_known || source_size > option_srcwinsz) {
    /* Modify block 0, change blocksize. */
    blksize = source_window_size / nblks;
    source->blksize = blksize;
    source->onblk = blksize;
    source->onlastblk = blksize;
    source->max_blkno = nblks - 1;

    lru[0].size = blksize;
    lru_size = nblks;

    /* Setup rest of blocks. */
    for (i = 1; i < lru_size; i += 1) {
      lru[i].blk = lru[0].blk + (blksize * i);
      main_lru_set_blkno(&lru[i], i);
      lru[i].size = blksize;
      main_blklru_list_push_back(&lru_list, &lru[i]);
    }
  }

  if (!sfile->size_known) {
    /* If the size is not know, we must use FIFO discipline. */
    do_src_fifo = 1;
  }

  /* Call the appropriate set_source method, handle errors, print
   * verbose message, etc. */
  if (sfile->size_known) {
    ret = xd3_set_source_and_size(stream, source, source_size);
  } else {
    ret = xd3_set_source(stream, source);
  }

  if (ret) {
    XPR(NT XD3_LIB_ERRMSG(stream, ret));
    return ret;
  }

  XD3_ASSERT(stream->src == source);
  XD3_ASSERT(source->blksize == blksize);

  if (option_verbose) {
    static shortbuf srcszbuf;
    static shortbuf srccntbuf;
    static shortbuf winszbuf;
    static shortbuf blkszbuf;
    static shortbuf nbufs;

    if (sfile->size_known) {
      short_sprintf(srcszbuf, "source size %s [%" XD3_Q "u]",
                    main_format_bcnt(source_size, &srccntbuf), source_size);
    } else {
      short_sprintf(srcszbuf, "%s", "source size unknown");
    }

    nbufs.buf[0] = 0;

    if (option_verbose > 1) {
      short_sprintf(nbufs, " #bufs %" XD3_W "u", lru_size);
    }

    XPR(NT "source %s %s blksize %s window %s%s%s\n", sfile->filename,
        srcszbuf.buf, main_format_bcnt(blksize, &blkszbuf),
        main_format_bcnt(option_srcwinsz, &winszbuf), nbufs.buf,
        do_src_fifo ? " (FIFO)" : "");
  }

  return 0;
}

/* The encoder opens the source immediately; the decoder waits for the
 * application header. */
static int main_set_source(xd3_stream *stream, xd3_cmd cmd, main_file *sfile,
                           xd3_source *source) {
  xoff_t source_size = 0;
  int ret;

  if (allow_fake_source) {
    sfile->mode = XO_READ;
    sfile->realname = sfile->filename;
    sfile->nread = 0;
  } else {
    int from_stdin = strcmp(sfile->filename, "-") == 0;
    if (from_stdin) {
      main_file_set_stdin(sfile);
    } else if ((ret = main_file_open(sfile, sfile->filename, XO_READ))) {
      return ret;
    }
    sfile->size_known = (main_file_stat(sfile, &source_size) == 0);
    if (from_stdin && sfile->size_known) {
      if ((ret = main_file_tell(sfile, &sfile->source_start))) {
        XPR(NT "cannot determine source stdin position: %s\n",
            xd3_mainerror(ret));
        return ret;
      }
      source_size -= xd3_min(source_size, sfile->source_start);
#if XD3_ARMOR
      /* Reopening stdin by name to hash it would include the skipped prefix. */
      if (cmd == CMD_ENCODE && !option_no_armor && option_use_appheader &&
          option_appheader == NULL && sfile->source_start != 0) {
        XPR(NT "use -a to encode from a positioned stdin source\n");
        return XD3_INVALID_INPUT;
      }
#endif
    }
  }
  return main_init_source_cache(stream, cmd, sfile, source, source_size);
}

static int main_getblk_lru(xd3_source *source, xoff_t blkno,
                           main_blklru **blrup, int *is_new) {
  main_blklru *blru = NULL;

  (*is_new) = 0;

  if (do_src_fifo) {
    /* Direct lookup assumes sequential scan w/o skipping blocks. */
    int idx = (int)(blkno % lru_size);
    blru = &lru[idx];
    if (blru->blkno == blkno) {
      (*blrup) = blru;
      return 0;
    }
    /* No going backwards in a sequential scan. */
    if (blru->blkno != XD3_INVALID_OFFSET && blru->blkno > blkno) {
      return XD3_TOOFARBACK;
    }
  } else {
    for (blru = lru_hash[blkno & lru_hash_mask]; blru != NULL;
         blru = blru->hnext) {
      if (blru->blkno == blkno) {
        main_blklru_list_remove(blru);
        main_blklru_list_push_back(&lru_list, blru);
        (*blrup) = blru;
        IF_DEBUG1(DP(RINT "[getblk_lru] HIT blkno = %" XD3_Q
                          "u lru_size=%" XD3_W "u\n",
                     blkno, lru_size));
        return 0;
      }
    }
    IF_DEBUG1(DP(RINT "[getblk_lru] MISS blkno = %" XD3_Q "u lru_size=%" XD3_W
                      "u\n",
                 blkno, lru_size));
  }

  if (do_src_fifo) {
    int idx = (int)(blkno % lru_size);
    blru = &lru[idx];
  } else {
    XD3_ASSERT(!main_blklru_list_empty(&lru_list));
    blru = main_blklru_list_pop_front(&lru_list);
    main_blklru_list_push_back(&lru_list, blru);
  }

  lru_filled += 1;
  (*is_new) = 1;
  (*blrup) = blru;
  main_lru_set_blkno(blru, XD3_INVALID_OFFSET);
  return 0;
}

static int main_read_seek_source(xd3_stream *stream, xd3_source *source,
                                 xoff_t blkno) {
  xoff_t pos = blkno * source->blksize;
  main_file *sfile = (main_file *)source->ioh;
  main_blklru *blru;
  int is_new;
  size_t nread = 0;
  int ret = 0;

  if (!sfile->seek_failed) {
    if (XOFF_T_OVERFLOW(sfile->source_start, pos)) {
      stream->msg = "source seek offset overflow";
      return XD3_INVALID_INPUT;
    }
    ret = main_file_seek(sfile, sfile->source_start + pos);

    if (ret == 0) {
      sfile->source_position = pos;
    }
  }

  if (sfile->seek_failed || ret != 0) {
    /* For an unseekable file (or other seek error, does it
     * matter?) */
    if (sfile->source_position > pos) {
      /* Could assert !IS_ENCODE(), this shouldn't happen
       * because of do_src_fifo during encode. */
      if (!option_quiet) {
        XPR(NT "source can't seek backwards; requested block offset "
               "%" XD3_Q "u source position is %" XD3_Q "u\n",
            pos, sfile->source_position);
      }

      sfile->seek_failed = 1;
      stream->msg = "non-seekable source: "
                    "copy is too far back (try raising -B)";
      return XD3_TOOFARBACK;
    }

    /* There's a chance here, that an genuine lseek error will cause
     * xdelta3 to shift into non-seekable mode, entering a degraded
     * condition.  */
    if (!sfile->seek_failed && option_verbose) {
      XPR(NT "source can't seek, will use FIFO for %s\n", sfile->filename);

      if (option_verbose > 1) {
        XPR(NT "seek error at offset %" XD3_Q "u: %s\n", pos,
            xd3_mainerror(ret));
      }
    }

    sfile->seek_failed = 1;

    if (option_verbose > 1 && pos != sfile->source_position) {
      XPR(NT "non-seekable source skipping %" XD3_Q "u bytes @ %" XD3_Q "u\n",
          pos - sfile->source_position, sfile->source_position);
    }

    while (sfile->source_position < pos) {
      xoff_t skip_blkno;
      usize_t skip_offset;

      xd3_blksize_div(sfile->source_position, source, &skip_blkno,
                      &skip_offset);

      /* Read past unused data */
      XD3_ASSERT(pos - sfile->source_position >= source->blksize);
      XD3_ASSERT(skip_offset == 0);

      if ((ret = main_getblk_lru(source, skip_blkno, &blru, &is_new))) {
        return ret;
      }

      XD3_ASSERT(is_new);
      main_lru_set_blkno(blru, skip_blkno);

      if ((ret = main_read_primary_input(sfile, (uint8_t *)blru->blk,
                                         source->blksize, &nread))) {
        return ret;
      }

      if (nread != source->blksize) {
        IF_DEBUG1(
            DP(RINT "[getblk] short skip block nread = %" XD3_Z "u\n", nread));
        stream->msg = "non-seekable input is short";
        return XD3_INVALID_INPUT;
      }

      sfile->source_position += nread;
      blru->size = nread;

      IF_DEBUG1(DP(RINT "[getblk] skip blkno %" XD3_Q "u size %" XD3_W "u\n",
                   skip_blkno, blru->size));

      XD3_ASSERT(sfile->source_position <= pos);
    }
  }

  return 0;
}

/* This is the callback for reading a block of source.  This function
 * is blocking and it implements a small LRU.
 *
 * Note that it is possible for main_input() to handle getblk requests
 * in a non-blocking manner.  If the callback is NULL then the caller
 * of xd3_*_input() must handle the XD3_GETSRCBLK return value and
 * fill the source in the same way.  See xd3_getblk for details.  To
 * see an example of non-blocking getblk, see xdelta-test.h. */
static int main_getblk_func(xd3_stream *stream, xd3_source *source,
                            xoff_t blkno) {
  int ret = 0;
  xoff_t pos = blkno * source->blksize;
  main_file *sfile = (main_file *)source->ioh;
  main_blklru *blru;
  int is_new;
  size_t nread = 0;

  if (allow_fake_source) {
    source->curblkno = blkno;
    source->onblk = 0;
    source->curblk = lru[0].blk;
    lru[0].size = 0;
    return 0;
  }

  if ((ret = main_getblk_lru(source, blkno, &blru, &is_new))) {
    return ret;
  }

  if (!is_new) {
    source->curblkno = blkno;
    source->onblk = blru->size;
    source->curblk = blru->blk;
    lru_hits++;
    return 0;
  }

  lru_misses += 1;

  if (pos != sfile->source_position) {
    /* Only try to seek when the position is wrong.  This means the
     * decoder will fail when the source buffer is too small, but
     * only when the input is non-seekable. */
    if ((ret = main_read_seek_source(stream, source, blkno))) {
      return ret;
    }
  }

  XD3_ASSERT(sfile->source_position == pos);

  if ((ret = main_read_primary_input(sfile, (uint8_t *)blru->blk,
                                     source->blksize, &nread))) {
    return ret;
  }

  /* Save the last block read, used to handle non-seekable files. */
  sfile->source_position = pos + nread;

  if (option_verbose > 3) {
    if (blru->blkno != XD3_INVALID_OFFSET) {
      if (blru->blkno != blkno) {
        XPR(NT "source block %" XD3_Q "u read %" XD3_Z "u ejects %" XD3_Q
               "u (lru_hits=%u, "
               "lru_misses=%u, lru_filled=%u)\n",
            blkno, nread, blru->blkno, lru_hits, lru_misses, lru_filled);
      } else {
        XPR(NT "source block %" XD3_Q "u read %" XD3_Z "u (lru_hits=%u, "
               "lru_misses=%u, lru_filled=%u)\n",
            blkno, nread, lru_hits, lru_misses, lru_filled);
      }
    } else {
      XPR(NT "source block %" XD3_Q "u read %" XD3_Z
             "u (lru_hits=%u, lru_misses=%u, "
             "lru_filled=%u)\n",
          blkno, nread, lru_hits, lru_misses, lru_filled);
    }
  }

  source->curblk = blru->blk;
  source->curblkno = blkno;
  source->onblk = nread;
  blru->size = nread;
  main_lru_set_blkno(blru, blkno);

  IF_DEBUG1(DP(RINT "[main_getblk] blkno %" XD3_Q "u onblk %" XD3_Z
                    "u pos %" XD3_Q "u "
                    "srcpos %" XD3_Q "u\n",
               blkno, nread, pos, sfile->source_position));

  return 0;
}
