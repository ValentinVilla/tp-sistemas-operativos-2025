#ifndef GESTOR_WORKER_H_
#define GESTOR_WORKER_H_

#include <stdlib.h>
#include <stdio.h>
#include <stdbool.h>
#include <pthread.h>
#include <unistd.h>
#include <string.h>
#include <utils/utils.h>
#include "parser_query.h"
#include "memoria_interna.h"

// GLOBALES
extern t_log* worker_logger;
extern t_config* worker_config;
extern int socket_master;           // Socket DISPATCH (EJECUTAR_QUERY)
extern int socket_master_interrupt; // Socket INTERRUPT (DESALOJAR_QUERY, AVISO_FINALIZACION)
extern int socket_storage;

// CONFIG MASTER
extern char* IP_MASTER;
extern char* PUERTO_MASTER;
extern char* LOG_LEVEL;
extern char* PATH_QUERIES;

// CONFIG STORAGE
extern char* IP_STORAGE;
extern char* PUERTO_STORAGE;
extern int BLOCK_SIZE;

// CONFIG WORKER
extern int TAM_MEMORIA;
extern int RETARDO_MEMORIA;
extern char* ALGORITMO_REEMPLAZO;

// PARAMETROS DE EJECUCION
extern char* archivo_config;
extern int worker_id;

// ESTADO DE EJECUCION
extern bool ejecutando_query;
extern uint32_t query_actual_id;
extern int pc_actual;
extern pthread_mutex_t mx_ejecucion;


// ESTRUCTURAS
typedef struct {
    uint32_t query_id;
    char* path_query;
    int pc_inicial;
} datos_query_t;

// FUNCIONES
void procesar_argumentos(int argc, char* argv[]);
void conectar_al_master();
void conectar_al_master_interrupt();
void conectar_al_storage();
void procesar_mensajes_master();
void procesar_interrupciones_master();
void* hilo_procesar_interrupciones_master(void* arg);
void ejecutar_query(void* arg);
void ejecutar_instruccion(instruccion_t* inst, uint32_t query_id);
bool recibir_respuesta_storage(uint32_t query_id, op_code operacion_esperada, char** out_error_msg);
void finalizar_query_con_error(uint32_t query_id, const char* mensaje_error);

#endif