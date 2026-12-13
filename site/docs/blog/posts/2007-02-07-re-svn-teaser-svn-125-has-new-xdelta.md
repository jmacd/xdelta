---
original_title: ""
date:
  created: 2007-02-07T08:00:00.000-08:00
  updated: 2007-02-08T08:36:04.986-08:00
authors: ["jmacd"]
---

# Post from 2007-02-07 08:00

<div class="blogger-post">
Re: SVN teaser<br /><br />SVN 125 has a new <tt>XDELTA</tt> environment variable for passing flags off the command-line, so you can use xdelta3 in conjunction with tar:<ul><tt><pre>export XDELTA<br />XDELTA="-s source-1.tar"<br />TAR="tar --use-compress-program=xdelta3"<br />$TAR -cvf source-1-source2.tar.vcdiff source-2/<br />...<br />$TAR -xvf source-1-source2.tar.vcdiff source-2/file</pre></tt></ul>This creates/extracts-from a delta-compressed tar file, without using intermediate files.
</div>
