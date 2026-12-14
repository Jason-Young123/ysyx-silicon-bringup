#include "wifi.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>

#define LINK(s) wifi_parse_link((const uint8_t *)(s),sizeof(s)-1u,&link)
#define IP(s) wifi_parse_ip((const uint8_t *)(s),sizeof(s)-1u,ip)

int main(void) {
    wifi_ap_t ap={.ssid="a,b\"c\\d",.bssid={0x88,0x52,4,0xb5,0x72,0x31},.auth=3};
    char cmd[256];
    assert(wifi_join_command(cmd,sizeof(cmd),&ap,"a,b\"c\\d!"));
    assert(!strcmp(cmd,"AT+CWJAP_CUR=\"a\\,b\\\"c\\\\d\",\"a\\,b\\\"c\\\\d!\",\"88:52:04:b5:72:31\""));
    assert(wifi_join_command(cmd,sizeof(cmd),&ap,""));
    assert(strstr(cmd,",\"\",\"88:52:04:b5:72:31\""));
    assert(!wifi_join_command(cmd,8,&ap,"0123456789"));
    assert(!wifi_join_command(cmd,sizeof(cmd),&ap,"bad\r\nAT"));
    char max[65]; memset(max,'\\',64); max[64]=0;
    memset(ap.ssid,',',32); ap.ssid[32]=0;
    assert(wifi_join_command(cmd,sizeof(cmd),&ap,max));
    assert(strlen(cmd)<sizeof(cmd));
    ap.ssid[0]=0; assert(!wifi_join_command(cmd,sizeof(cmd),&ap,max));
    wifi_link_t link;
    assert(LINK("\r\nNo AP\r\n\r\nOK\r\n")==WIFI_OK && !link.connected);
    assert(LINK("+CWJAP_CUR:\"608\",\"50:92:6a:f6:04:1a\",1,-40\r\n\r\nOK\r\n")==WIFI_OK && link.connected);
    assert(!strcmp(link.ssid,"608") && link.bssid[5]==0x1a && link.channel==1 && link.rssi==-40);
    assert(LINK("+CWJAP:\"a\\,b\",\"50:92:6a:f6:04:1a\",11,-90\r\nOK\r\n")==WIFI_OK && link.connected && !strcmp(link.ssid,"a,b"));
    assert(LINK("+CWJAP_CUR:\"bad\",\"50:92:6a:f6:04\",1,-40\r\nOK\r\n")==WIFI_PROTOCOL && !link.connected);
    assert(LINK("OK\r\n")==WIFI_PROTOCOL);
    char ip[16];
    assert(IP("+CIFSR:STAIP,\"172.20.10.2\"\r\n+CIFSR:STAMAC,\"b8:7b:4d:f1:36:48\"\r\nOK\r\n"));
    assert(!strcmp(ip,"172.20.10.2"));
    assert(!IP("+CIFSR:STAIP,\"0.0.0.0\"\r\nOK\r\n"));
    assert(!IP("+CIFSR:STAIP,\"256.1.1.1\"\r\nOK\r\n"));
    assert(!IP("+CIFSR:APIP,\"192.168.4.1\"\r\nOK\r\n"));
    puts("WiFi manager parser/command PASS"); return 0;
}
