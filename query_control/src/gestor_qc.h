#ifndef GESTOR_QC_H_
#define GESTOR_QC_H_

#include <stdlib.h>
#include <stdio.h>
#include <stdbool.h>
#include <utils/utils.h>

// GLOBALES
extern t_log* qc_logger;
extern t_config* qc_config;
extern int socket_master;

// CONFIG
extern char* IP_MASTER;
extern char* PUERTO_MASTER;
extern char* LOG_LEVEL;

// PARAMETROS DE EJECUCION
extern char* archivo_config;
extern char* archivo_query;
extern int prioridad;

// FUNCIONES
void procesar_argumentos(int argc, char* argv[]);
void conectar_al_master();
void enviar_solicitud_query();
void procesar_mensajes_master();

#endif