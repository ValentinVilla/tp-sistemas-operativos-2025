#ifndef GESTOR_MASTER_H_
#define GESTOR_MASTER_H_

#include <stdlib.h>
#include <stdio.h>
#include <stdbool.h>           
#include <utils/utils.h>

//enums
typedef enum {
    NEW = 0,
    READY,
    EXEC,
    EXIT
} estado_t;

//globales

extern t_log* master_logger;
extern t_config* master_config;
extern int socket_servidor;

//==========CONFIG============//
extern char* PUERTO_ESCUCHA;
extern char* ALGORITMO_PLANIFICACION;
extern char* TIEMPO_AGING;
extern char* LOG_LEVEL;

//estructuras

typedef struct {
    int id;            //lo pasa el worker al conectar
    int socket_fd;     //socket con ese worker
    bool ocupado;      //true si está ejecutando una query
    int query_id;      //id de la query que está corriendo o -1
} t_worker;

typedef struct {
    int id;            //lo asigna el master al conectar
    int fd;            //socket con ese qc
    bool conectado;    //estado actual
}t_qc;

typedef struct{
    int query_id;      //lo asigna el master y es autoincremental
    int qc_id;         //qc que disparó la query
    int prioridad;     // 0 es la mas alta
    estado_t estado;        //NEW ->READY -> EXEC -> EXIT
    char *path;        //path del archivo .query
    int pc;            //proxima linea del .query
    int worker_id;     //worker que está ejecutando la query (-1 si no está asignada)
}query_t;              //sería como el PCB

//static int siguiente_id_query = 0;
//tiene que tener un mutex para evitar race condiction
//static pthread_mutex_t mutex_id_query = PTHREAD_MUTEX_INITIALIZER; //nose si va con "static" ni idea
#endif
