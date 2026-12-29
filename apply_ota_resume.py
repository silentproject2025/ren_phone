#!/usr/bin/env python3
# OTA_RESUME_V1: unduhan firmware yang putus dilanjutkan dengan HTTP Range. Jalankan di root repo.
import subprocess, sys, re
P='firmware/phone/phone.ino'
s=open(P,encoding='utf-8').read()
if 'OTA_RESUME_V1' in s:
    if 'OTA_WAIT_V1' in s: sys.exit('sudah terpasang')
    old='  delay(2000);\n  if(WiFi.status() == WL_CONNECTED'
    if s.count(old)!=1: sys.exit('gagal: baris resume tidak cocok')
    open(P,'w',encoding='utf-8').write(s.replace(old, '  delay(2000);\n  if(WiFi.status() != WL_CONNECTED){   // OTA_WAIT_V1: tunggu WiFi kembali, maks 60 dtk\n    WiFi.reconnect();\n    for(int w = 0; w < 120 && WiFi.status() != WL_CONNECTED; w++) delay(500);\n  }\n' + '  if(WiFi.status() == WL_CONNECTED'))
    print('OTA_WAIT_V1 ditambahkan'); sys.exit(0)
def one(old,new):
    global s
    if s.count(old)!=1: sys.exit('gagal: %r (%d)'%(old[:60],s.count(old)))
    s=s.replace(old,new)
a=s.index('bool updInstallFromURLOnce(const String& url){')
a=s.index('  while(http.connected() && written < (size_t)contentLen){', a)
b=s.index('  updDrawPhase(RPTR("Memverifikasi firmware..."));', a)
loop=s[a:b]
i=loop.index('      if(millis() - lastData > 15000){'); j=loop.index('      delay(2);', i)
loop=loop[:i]+'      if(millis() - lastData > 15000) break;   // macet: sambung ulang\n'+loop[j:]
k=loop.rindex('  http.end();')
loop=loop[:k]
new='''  for(int resume = 0;;){   // OTA_RESUME_V1
'''+loop+'''  if(written >= (size_t)contentLen || ++resume > 8) break;
  Serial.printf("[Update] putus di %u/%d, sambung ulang ke-%d\\n", (unsigned)written, contentLen, resume);
  updDrawPhase(RPTR("Menyambung ulang..."));
  http.end();
  if(isHttps) secureClient.stop(); else plainClient.stop();
  delay(2000);
  if(WiFi.status() != WL_CONNECTED){   // OTA_WAIT_V1: tunggu WiFi kembali, maks 60 dtk
    WiFi.reconnect();
    for(int w = 0; w < 120 && WiFi.status() != WL_CONNECTED; w++) delay(500);
  }
  if(WiFi.status() == WL_CONNECTED && (isHttps ? http.begin(secureClient, url) : http.begin(plainClient, url))){
    http.addHeader("Range", "bytes=" + String((unsigned)written) + "-");
    if(http.GET() == 206 && http.getSize() == contentLen - (int)written) stream = http.getStreamPtr();
    else http.end();   // server menolak Range: jangan campur data
  }
  lastData = millis();
  }
  http.end();
  if(written < (size_t)contentLen){
    Update.abort();
    updShowResult(false, RPTR("Koneksi terputus saat mengunduh"));
    return false;
  }
'''
s=s[:a]+new+s[b:]
one('why + " - file mungkin korup/tidak lengkap"','why + " - " + RPTR("file mungkin korup/tidak lengkap")')
open(P,'w',encoding='utf-8').write(s)
T='tools/i18n_pairs.txt'
L=open(T,encoding='utf-8').read()
x=next(l for l in L.split('\n') if l.startswith('Kalkulator'))
sep=x[len('Kalkulator'):-len('Calculator')]
have={l.split(sep)[0] for l in L.split('\n')}
with open(T,'a',encoding='utf-8') as f:
    for i,e in [('Menyambung ulang...','Reconnecting...'),('Koneksi terputus saat mengunduh','Connection lost during download'),('file mungkin korup/tidak lengkap','file may be corrupted or incomplete')]:
        if i not in have: f.write(i+sep+e+'\n')
subprocess.check_call([sys.executable,'tools/gen_i18n.py'])
print('OTA_RESUME_V1 terpasang')
