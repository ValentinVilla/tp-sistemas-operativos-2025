#ifndef UTILS_HELLO_H_
#define UTILS_HELLO_H_

#include <stdlib.h>
#include <stdio.h>
#include <commons/log.h>
#include <commons/config.h>
#include<commons/collections/list.h>
#include <pthread.h>

#include <sys/socket.h>
#include <netdb.h>
#include <unistd.h>
#include <string.h>

typedef enum
{
	HANDSHAKE_QC,
	HANDSHAKE_WORKER,
	HANDSHAKE_WORKER_DISPATCH,   // Handshake para socket de EJECUTAR_QUERY
	HANDSHAKE_WORKER_INTERRUPT,  // Handshake para socket de interrupciones
	AVISO_FINALIZACION,
	EJECUTAR_QUERY,
	DESALOJAR_QUERY,
	MENSAJE_LECTURA,
	RESPUESTA_DESALOJO,
	QUERY_TERMINADA,

	// Usados en storage
	OP_CREATE_FILE,
	OP_TRUNCATE_FILE,
	OP_TAG_FILE,
	OP_COMMIT_TAG,
	OP_WRITE_BLOCK,
	OP_READ_BLOCK,
	OP_DELETE_TAG

}op_code;

typedef struct
{
	int size;
	void* stream;
} t_buffer;

typedef struct
{
	op_code codigo_operacion;
	t_buffer* buffer;
} t_paquete;


int iniciar_servidor(t_log *logger, const char *name, char *puerto);
int esperar_cliente(t_log* logger, const char* name, int socket_servidor);
int crear_conexion(t_log* logger, const char* server_name, char* ip, char* puerto);
t_buffer* recv_buffer(int socket_cliente);

//BUFFER//

t_buffer* crear_buffer();
void add_to_buffer(t_buffer* unBuffer, void* new_stream, int new_size);
void add_int_to_buffer(t_buffer* unBuffer, int int_value);
void add_string_to_buffer(t_buffer* unBuffer, char* string_value);
void add_uint32_to_buffer(t_buffer* unBuffer, uint32_t uint32_value);

void* extraer_de_buffer(t_buffer* unBuffer);
int extraer_int_de_buffer(t_buffer* unBuffer);
char* extraer_string_de_buffer(t_buffer* unBuffer);
uint32_t extraer_uint32_de_buffer(t_buffer* unBuffer);

//PAQUETE//

t_paquete* crear_paquete(op_code code, t_buffer* unBuffer);
void* serializar_paquete(t_paquete* paquete, int bytes);
void enviar_paquete(t_paquete* paquete, int socket_cliente);


//===================PROTOCOLOS======================//








#endif
