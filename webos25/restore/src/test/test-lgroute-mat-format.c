#include <assert.h>
#include <stdio.h>
#include "../lgroute-mat-format.h"

static long word[5];
static int writes, fail_read, fail_write, partial;

static int get (long *out)
{
  if (fail_read)
    return -1;
  memcpy (out, word, sizeof word);
  return 0;
}

static int set (const long *out)
{
  writes++;
  if (!fail_write || partial)
    memcpy (word, out, sizeof word);
  return fail_write ? -1 : 0;
}

static LgMatFormat reset (void)
{
  memcpy (word, lgmat_old, sizeof word);
  writes = fail_read = fail_write = partial = 0;
  return (LgMatFormat) { 0 };
}

int main (void)
{
  LgMatFormat s = reset ();
  assert (!lgmat_apply (&s, get, set));
  assert (!lgmat_check (&s, get));
  assert (writes == 1);
  assert (lgmat_apply (&s, get, set) < 0 && writes == 1);
  assert (!lgmat_restore (&s, get, set) && writes == 2);
  assert (!memcmp (word, lgmat_old, sizeof word));
  assert (!lgmat_restore (&s, get, set) && writes == 2);

  s = reset ();
  word[1] = 5;
  assert (lgmat_apply (&s, get, set) < 0 && !writes);
  assert (!lgmat_restore (&s, get, set) && !writes);

  s = reset ();
  memcpy (word, lgmat_target, sizeof word);
  assert (lgmat_apply (&s, get, set) < 0 && !writes);
  assert (!lgmat_restore (&s, get, set) && !writes);

  s = reset ();
  assert (!lgmat_apply (&s, get, set));
  word[1] = 5;
  assert (lgmat_check (&s, get) < 0);
  assert (lgmat_restore (&s, get, set) == 1 && writes == 1 && word[1] == 5);

  s = reset ();
  fail_write = 1;
  assert (lgmat_apply (&s, get, set) < 0);
  fail_write = 0;
  assert (!lgmat_restore (&s, get, set) && writes == 1);

  s = reset ();
  fail_write = partial = 1;
  assert (lgmat_apply (&s, get, set) < 0);
  fail_write = 0;
  assert (!lgmat_restore (&s, get, set) && writes == 2);

  s = reset ();
  fail_read = 1;
  assert (lgmat_apply (&s, get, set) < 0 && !writes);
  assert (!lgmat_restore (&s, get, set));

  s = reset ();
  assert (!lgmat_apply (&s, get, set));
  fail_read = 1;
  assert (lgmat_restore (&s, get, set) < 0 && writes == 1);

  s = reset ();
  assert (!lgmat_apply (&s, get, set));
  fail_write = 1;
  assert (lgmat_restore (&s, get, set) < 0 && writes == 2);

  puts ("MAT format: nine scenarios passed");
  return 0;
}
