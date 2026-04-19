#ifndef CLI_H
#define CLI_H

#include <stdint.h>
#include <stddef.h>

#define CLI_MAX_LINE    256
#define CLI_MAX_TOKENS  16
#define CLI_MAX_RESP    1152

typedef struct {
    char  *tokens[CLI_MAX_TOKENS];
    int    count;
} cli_tokens_t;

// 공백 기준 토크나이저 — line 버퍼를 in-place 분할
int  cli_tokenize(char *line, cli_tokens_t *out);

// 최상위 디스패처 — JSON 결과를 resp 버퍼에 기록
void cli_dispatch(cli_tokens_t *tokens, char *resp, size_t resp_size);

// UART CLI 태스크 (FreeRTOS)
void cli_task(void *arg);

#endif // CLI_H
