/* Synthetic profile 4 NLQ mappings. No Dolby or video test assets are needed. */
#include "../felshvc.c"
#include <stdio.h>
#include <assert.h>

/* Identity chroma, a half-slope luma mapping, and fixed-point NLQ values. */
static void
make_rpu (Buffer * b, FelShvcProfile profile, unsigned first, unsigned threshold, bool zero)
{
  const unsigned offset[3] = { 222, 456, 474 };
  int c;

  b->bits = 0;
  put (b, 0x19, 8);
  put (b, 2, 6);
  put (b, 18, 11);
  put (b, 0, 8);
  put (b, 1, 1);               /* sequence information */
  put (b, 0, 3);               /* fixed point */
  put_ue (b, 23);
  put (b, 0, 3);
  put_ue (b, 2);               /* BL and EL: 10 bits */
  put_ue (b, 2);
  put_ue (b, 6);               /* VDR: 14 bits */
  put (b, 0, 8);               /* no compression, residual present, no previous RPU */
  for (c = 0; c < 3; c++)
    put_ue (b, 0);
  for (c = 0; c < 3; c++) {
    put_ue (b, 0);             /* two pivots */
    put (b, 0, 10);
    put (b, 1023, 10);
  }
  put (b, 0, 3);               /* linear NLQ */
  put (b, first, 10);
  put (b, 1023, 10);
  put_ue (b, 0);
  put_ue (b, 0);
  for (c = 0; c < 3; c++) {
    put_ue (b, 0);             /* polynomial */
    put_ue (b, 0);             /* order 1 */
    put (b, 0, 1);
    put_se (b, 0);
    put (b, 0, 23);
    put_se (b, c != 0);
    put (b, c == 0 ? 1 << 22 : 0, 23);
  }
  for (c = 0; c < 3; c++) {
    put (b, profile == DV_PROFILE_4 ? offset[c] : 512, 10);
    put_ue (b, 0);
    put (b, zero ? 0 : profile == DV_PROFILE_4 ? 1000000 : 4190208, 23);
    put_ue (b, 0);
    put (b, zero ? 0 : 8192, 23);
    put_ue (b, 0);
    put (b, threshold, 23);
  }
  align (b);
  put (b, rpu_crc (b->data + 1, b->bits / 8 - 1), 32);
  put (b, 0x80, 8);
}

static void
check_rpu (FelShvcProfile input_profile, FelShvcProfile profile, unsigned first, unsigned threshold, bool zero,
    bool accepted)
{
  FelShvc *s = felshvc_new (0, profile);
  Buffer b = { 0 };
  Meta *meta = calloc (1, sizeof *meta);
  int c;
  assert (s && meta);
  assert (s->profile == profile);
  make_rpu (&b, input_profile, first, threshold, zero);
  assert (!b.failed);
  FelShvcResult result = parse_rpu (s, &b, meta);
  if ((result == FELSHVC_OK) != accepted)
    fprintf (stderr, "input profile=%d converter profile=%d first=%u threshold=%u zero=%d: %s\n",
        input_profile, profile, first, threshold, zero, s->reason);
  assert ((result == FELSHVC_OK) == accepted);
  if (accepted) {
    assert (meta->sum && meta->rpu.bits);
    if (profile == DV_PROFILE_7)
      assert (meta->log2_weight_denom == 6);
    else {
      assert (meta->log2_weight_denom == (zero ? 6 : 5));
      assert (meta->weight[0].main == (zero ? 128 : 64));
      assert (meta->weight[0].el == (zero ? 0 : 128));
      for (c = 0; c < 3; c++) {
        int base = 1 << meta->log2_weight_denom;
        assert (meta->weight[c].main - base >= -128 && meta->weight[c].main - base <= 127);
        assert (meta->weight[c].el - base >= -128 && meta->weight[c].el - base <= 127);
        if (zero)
          assert (meta->weight[c].el == 0);
      }
    }
  }
  s->wrapped = s->opened = true;
  s->result = FELSHVC_OK;
  assert (can_lose_el (s) == (profile == DV_PROFILE_7));
  free_meta (meta);
  clear (&b);
  felshvc_free (s);
}

int
main (int argc, char **argv)
{
  /* The MP4 integration test uses the same synthetic RPU in every access unit. */
  if (argc == 2 && !strcmp (argv[1], "--rpu")) {
    Buffer rpu = { 0 }, nal = { 0 };

    make_rpu (&rpu, DV_PROFILE_4, 0, 0, false);
    put_nal (&nal, NAL_RPU, 0, 0, &rpu);
    assert (!rpu.failed && !nal.failed);
    assert (fwrite (nal.data, 1, nal.bits / 8, stdout) == nal.bits / 8);
    clear (&nal);
    clear (&rpu);
    return 0;
  }
  assert (argc == 1);
  assert (felshvc_new (0, (FelShvcProfile) 0) == NULL);
  check_rpu (DV_PROFILE_4, DV_PROFILE_4, 0, 0, false, true);
  check_rpu (DV_PROFILE_4, DV_PROFILE_7, 0, 0, false, false);
  check_rpu (DV_PROFILE_4, DV_PROFILE_4, 0, 0, true, true);
  check_rpu (DV_PROFILE_4, DV_PROFILE_4, 1, 0, false, false);
  check_rpu (DV_PROFILE_4, DV_PROFILE_4, 0, 1, false, false);
  check_rpu (DV_PROFILE_7, DV_PROFILE_7, 0, 0, false, true);
  puts ("ok    profile 4 NLQ: separate opt-in, bounded weights, zero residual and refusals; profile 7 unchanged");
  return 0;
}
