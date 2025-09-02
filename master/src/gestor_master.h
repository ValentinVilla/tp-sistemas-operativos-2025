#ifndef GESTOR_MASTER_H_
#define GESTOR_MASTER_H_

#include <stdlib.h>
#include <stdio.h>
#include <utils/utils.h>

extern t_log* master_logger;
extern t_config* master_config;

//==========COINFIG============//
extern char* PUERTO_ESCUCHA;
extern char* ALGORITMO_PLANIFICACION;
extern char* TIEMPO_AGING;
extern char* LOG_LEVEL;

typedef struct {
    int id;            //nombre y que se yo...
    int socket_fd;         
} t_worker;



#endif
