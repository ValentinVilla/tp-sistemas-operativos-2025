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

// GLOBALES
extern t_log* worker_logger;
extern t_config* worker_config;
extern int socket_master;

// CONFIG
extern char* IP_MASTER;
extern char* PUERTO_MASTER;
extern char* LOG_LEVEL;
extern char* PATH_QUERIES;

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
void procesar_mensajes_master();
void ejecutar_query(void* arg);
void ejecutar_instruccion(instruccion_t* inst, uint32_t query_id);

#endif