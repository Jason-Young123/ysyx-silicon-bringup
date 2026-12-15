#include "wifi.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define TEST_SCAN(x) wifi_parse_scan((const uint8_t *)(x),sizeof(x)-1u,&scan)
#define TEST_LINK(x) wifi_parse_link((const uint8_t *)(x),sizeof(x)-1u,&link)
int main(void) {
    static wifi_scan_result_t scan;wifi_link_t link;
    const char newer[]="+CWLAP:(3,\"JY\",-37,\"de:24:72:75:4a:54\",6,-1,-1,4,4,7,0)\r\nOK\r\n";
    TEST_SCAN(newer);assert(scan.count==1&&scan.invalid==0&&scan.ap[0].channel==6&&scan.ap[0].rssi==-37);
    const char older[]="+CWLAP:(3,\"abc\",-40,\"50:92:6a:f6:04:1a\",1,-2,0)\r\nOK\r\n";
    TEST_SCAN(older);assert(scan.count==1&&scan.invalid==0);
    const char short_row[]="+CWLAP:(3,\"JY\",-37,\"de:24:72:75:4a:54\",6)\r\nOK\r\n";
    TEST_SCAN(short_row);assert(scan.count==1&&scan.invalid==0);
    const char bad_scan[]="+CWLAP:(3,\"JY\",-37,\"de:24:72:75:4a:54\",6,4)\r\nOK\r\n";
    TEST_SCAN(bad_scan);assert(scan.invalid==1);
    TEST_SCAN(newer);char cmd[256];assert(wifi_join_command_modern(cmd,sizeof(cmd),&scan.ap[0],"a,b\"x"));
    assert(!strcmp(cmd,"AT+CWJAP=\"JY\",\"a\\,b\\\"x\",\"de:24:72:75:4a:54\""));
    assert(wifi_join_command(cmd,sizeof(cmd),&scan.ap[0],"simple")&&!strncmp(cmd,"AT+CWJAP_CUR=",13));
    const char modern_link[]="+CWJAP:\"JY\",\"de:24:72:75:4a:54\",6,-37,0,1,3,0,0\r\nOK\r\n";
    assert(TEST_LINK(modern_link)==WIFI_OK&&link.connected&&link.rssi==-37&&!strcmp(link.ssid,"JY"));
    const char old_link[]="+CWJAP_CUR:\"JY\",\"de:24:72:75:4a:54\",6,-37\r\nOK\r\n";
    assert(TEST_LINK(old_link)==WIFI_OK&&link.connected);
    const char no_link[]="\r\nOK\r\n";assert(TEST_LINK(no_link)==WIFI_OK&&!link.connected);
    const char bad_link[]="+CWJAP:\"JY\",\"de:24:72:75:4a:54\",6,-37,0\r\nOK\r\n";assert(TEST_LINK(bad_link)==WIFI_PROTOCOL);
    puts("ESP-AT legacy / 2.2 scan, join syntax, link metadata PASS");
}
