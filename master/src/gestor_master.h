#ifndef GESTOR_MASTER_H_
#define GESTOR_MASTER_H_

#include <stdlib.h>
#include <stdio.h>
#include <utils/utils.h>

extern t_log* master_logger;
extern t_config* master_config;
extern int socket_servidor;

//==========COINFIG============//
extern char* PUERTO_ESCUCHA;
extern char* ALGORITMO_PLANIFICACION;
extern char* TIEMPO_AGING;
extern char* LOG_LEVEL;


typedef struct {
    //int id;
    int socket_fd;
} t_query;

//static int siguiente_id_query = 0;
//tiene que tener un mutex para evitar race condiction
//static pthread_mutex_t mutex_id_query = PTHREAD_MUTEX_INITIALIZER; //nose si va con "static" ni idea
#endif
