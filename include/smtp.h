#ifndef YSYX_SMTP_H
#define YSYX_SMTP_H
#include <stdbool.h>
#include <stdint.h>
#include "net.h"

#define SMTP_ADDR_MAX 64u
#define SMTP_AUTH_MAX 64u
#define SMTP_SUBJECT_MAX 60u
#define SMTP_BODY_MAX 240u

typedef enum {
    SMTP_VALIDATE, SMTP_NETWORK, SMTP_CLOCK, SMTP_TLS, SMTP_GREETING,
    SMTP_EHLO, SMTP_AUTH, SMTP_FROM, SMTP_TO, SMTP_DATA, SMTP_ACCEPTED
} smtp_stage_t;

typedef struct {
    smtp_stage_t stage;
    int transport;              // NET_*; NET_OK when the SMTP server rejected a command
    uint16_t reply;             // SMTP reply code, never response text or credentials
    bool accepted, uncertain, close_failed;
} smtp_result_t;

typedef void (*smtp_progress_t)(smtp_stage_t stage);

// Provider registry. Disabled entries describe future providers without allowing
// an unvalidated TLS connection or collecting their credentials.
typedef enum { SMTP_PROVIDER_QQ, SMTP_PROVIDER_163, SMTP_PROVIDER_126, SMTP_PROVIDER_GMAIL, SMTP_PROVIDER_COUNT } smtp_provider_id_t;
typedef struct {
    const char *name, *host, *domain;
    uint16_t port;
    uint8_t ca_id;
    bool enabled;
} smtp_provider_t;
const smtp_provider_t *smtp_provider_get(smtp_provider_id_t id);
bool smtp_valid_from(smtp_provider_id_t id,const char *address);
smtp_result_t smtp_send_provider(smtp_provider_id_t id,const char *from,const char *auth_code,const char *to,
                                const char *subject,const char *body,smtp_progress_t progress);

bool smtp_valid_qq(const char *address);
bool smtp_valid_netease(const char *address);
void smtp_wipe(void *p,uint32_t n);
// Single synchronous transaction: QQ -> 163/126/yeah.net, TLS 465 (CA 0).
// No automatic retransmission. A lost reply after DATA means uncertain delivery.
// One owner, caller must erase auth_code after use. Progress callbacks must not use WiFi.
smtp_result_t smtp_send_qq(const char *from,const char *auth_code,const char *to,
                           const char *subject,const char *body,smtp_progress_t progress);
#endif
