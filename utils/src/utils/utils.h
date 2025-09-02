#ifndef UTILS_HELLO_H_
#define UTILS_HELLO_H_

#include <stdlib.h>
#include <stdio.h>
#include <commons/log.h>
#include <commons/config.h>
#include <pthread.h>

#include <sys/socket.h>
#include <netdb.h>
#include <unistd.h>
#include <string.h>

typedef struct
{
	int size;
	void* stream;
} t_buffer;

int iniciar_servidor(t_log *logger, const char *name, char *puerto);
int esperar_cliente(t_log* logger, const char* name, int socket_servidor);

t_buffer* recv_buffer(int socket_cliente);


//===================PROTOCOLOS======================//
typedef enum
{
	HANDSHAKE,
	
}op_code;








#endif
