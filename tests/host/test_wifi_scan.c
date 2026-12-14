#include "wifi.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static wifi_scan_result_t result;
static void parse(const char *data) { wifi_parse_scan((const uint8_t *)data, (uint32_t)strlen(data), &result); }

int main(void) {
#define TERM(v) wifi_text_terminal((const uint8_t *)(v), sizeof(v)-1u)
    assert(TERM("OK\r\n") == WIFI_OK);
    assert(TERM("\r\nOK\r\n\r\n") == WIFI_OK);
    assert(TERM("ERROR\r\n") == WIFI_AT_ERROR);
    assert(TERM("FAIL\r\n") == WIFI_AT_ERROR);
    assert(TERM("NOK\r\n") == WIFI_TIMEOUT);
    assert(TERM("XFAIL\r\n") == WIFI_TIMEOUT);
    assert(TERM("XERROR\r\n") == WIFI_TIMEOUT);
    assert(TERM("OK\r") == WIFI_TIMEOUT);
    assert(TERM("+CWLAP:(3,\"OK\",-56)\r\n") == WIFI_TIMEOUT);
#undef TERM
    parse("+CWLAP:(3,\"YSLWIFI_7231\",-56,\"88:52:04:b5:72:31\",1,-14,0)\r\n"
          "+CWLAP:(3,\"608\",-40,\"50:92:6a:f6:04:1a\",1,-2,0)\r\n"
          "+CWLAP:(4,\"\xE7\x8C\xB9\",-83,\"7c:99:2e:fc:2a:ee\",6,-11,0)\r\n\r\nOK\r\n");
    assert(result.count == 3 && result.total == 3 && !result.invalid);
    assert(!strcmp(result.ap[0].ssid, "608") && result.ap[0].rssi == -40);
    assert(result.ap[0].bssid[0] == 0x50 && result.ap[0].bssid[5] == 0x1a);
    assert(!strcmp(result.ap[2].ssid, "\xE7\x8C\xB9") && result.ap[2].channel == 6);
    parse("+CWLAP:(0,\"A\\,B\\\"C\\\\D\",-42,\"00:11:22:33:44:55\",11)\r\n"
          "+CWLAP:(3,\"\",-55,\"00:11:22:33:44:66\",1,0,0)\r\n"
          "+CWLAP:(3,\"broken\",-55,\"00:11:22:33:44\",1,0,0)\r\n"
          "+CWLAP:(3,\"partial\",-45,\"00:11:22:33:44:77\",1,0,0)");
    assert(result.count == 2 && result.invalid == 1);
    assert(!strcmp(result.ap[0].ssid,"A,B\"C\\D") && !result.ap[1].ssid[0]);
    parse("\r\nOK\r\n"); assert(!result.count && !result.total && !result.invalid);
    parse("+CWLAP:(4,\"12345678901234567890123456789012\",-127,\"AA:BB:CC:DD:EE:FF\",14)\r\n");
    assert(result.count == 1 && strlen(result.ap[0].ssid) == 32 && result.ap[0].rssi == -127);
    char data[8192]; size_t n = 0;
    for (unsigned i=0; i<70; ++i)
        n += (size_t)snprintf(data+n,sizeof(data)-n,"+CWLAP:(3,\"AP%02u\",-%u,\"00:11:22:33:44:55\",6,0,0)\r\n",i,100-i);
    parse(data); assert(result.total == 70 && result.count == 64 && !result.invalid);
    assert(result.ap[0].rssi == -31 && result.ap[63].rssi == -94);
    for (unsigned i=1;i<result.count;++i) assert(result.ap[i-1].rssi >= result.ap[i].rssi);
    puts("WiFi parser PASS");
    return 0;
}
