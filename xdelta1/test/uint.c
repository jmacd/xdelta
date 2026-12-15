#include "edsio.h"

int
main (void)
{
  static const guint8 data[] = {
    0xff, 0xff, 0xff, 0xff, 0x0f, /* G_MAXUINT32 */
    0x80, 0x80, 0x80, 0x80, 0x10, /* Out of range */
    0x80, 0x80, 0x80, 0x80, 0x80, /* Invalid continuation */
    0x01
  };
  SerialSource* source = edsio_simple_source (data, sizeof (data), SBF_None);
  guint32 value = 0;

  g_assert_true (source->next_uint (source, &value));
  g_assert_cmpuint (value, ==, G_MAXUINT32);

  g_assert_false (source->next_uint (source, &value));
  g_assert_false (source->next_uint (source, &value));
  g_assert_cmpuint (value, ==, G_MAXUINT32);

  /* The invalid continuation must not consume the next byte. */
  g_assert_true (source->next_uint (source, &value));
  g_assert_cmpuint (value, ==, 1);

  g_assert_true (source->source_close (source));
  source->source_free (source);
  return 0;
}
