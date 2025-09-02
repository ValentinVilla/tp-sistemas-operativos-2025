#ifndef UTILS_HELLO_H_
#define UTILS_HELLO_H_

#include <stdlib.h>
#include <stdio.h>
#include <commons/log.h>
#include <commons/config.h>
#include <pthread.h>

int esperar_cliente(t_log* logger, const char* name, int socket_servidor) ;


//===================PROTOCOLOS======================//
typedef enum
{
	HANDSHAKE,
	
}op_code;

typedef struct
{
	int size;
	void* stream;
} t_buffer;

#endif
