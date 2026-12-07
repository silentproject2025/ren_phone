#include <cassert>
#include <cstdio>
#include "../../firmware/phone/tls_verify.h"
int main() {
  // OFF: selalu insecure
  for (int c = 0; c < 2; c++) for (int b = 0; b < 2; b++) assert(rpTlsDecide(RP_TLS_OFF, c, b) == RP_TLS_ACT_INSECURE);
  // AUTO: verifikasi bila siap, selain itu turun ke insecure
  assert(rpTlsDecide(RP_TLS_AUTO, true, true) == RP_TLS_ACT_VERIFY);
  assert(rpTlsDecide(RP_TLS_AUTO, false, true) == RP_TLS_ACT_INSECURE);
  assert(rpTlsDecide(RP_TLS_AUTO, true, false) == RP_TLS_ACT_INSECURE);
  assert(rpTlsDecide(RP_TLS_AUTO, false, false) == RP_TLS_ACT_INSECURE);
  // STRICT: verifikasi atau tolak, tidak pernah insecure
  assert(rpTlsDecide(RP_TLS_STRICT, true, true) == RP_TLS_ACT_VERIFY);
  assert(rpTlsDecide(RP_TLS_STRICT, false, true) == RP_TLS_ACT_REFUSE);
  assert(rpTlsDecide(RP_TLS_STRICT, true, false) == RP_TLS_ACT_REFUSE);
  assert(rpTlsDecide(RP_TLS_STRICT, false, false) == RP_TLS_ACT_REFUSE);
  // nilai NVS rusak -> default (AUTO)
  assert(rpTlsClampMode(-1) == RP_TLS_DEFAULT_MODE && rpTlsClampMode(9) == RP_TLS_DEFAULT_MODE && rpTlsClampMode(2) == 2);
  assert(rpTlsDecide(77, true, true) == RP_TLS_ACT_VERIFY);
  assert(rpTlsErrIsCert(-0x2700) && !rpTlsErrIsCert(-0x7280));
  puts("tlsverify: semua tes lulus");
  return 0;
}
