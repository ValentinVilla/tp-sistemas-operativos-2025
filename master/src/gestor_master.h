#ifndef GESTOR_MASTER_H_
#define GESTOR_MASTER_H_

#include <stdlib.h>
#include <stdio.h>
#include <stdbool.h>           
#include <utils/utils.h>
#include "conexiones-master.h"

//enums
typedef enum {
    NEW,
    READY,
    EXEC,
    EXIT
} estado_t;


//MUTEX
extern uint32_t query_next_id;
extern pthread_mutex_t mx_query_id;

extern pthread_mutex_t mx_ready;
extern pthread_mutex_t mx_exec;
extern pthread_mutex_t mx_exit;
extern pthread_mutex_t mx_workers;

//VARIABLES AUXILIARES
extern uint32_t query_id_to_remove;
extern uint32_t query_id_to_remove1;
extern int worker_id_to_remove;

//GLOBALES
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
    int id;                  //lo pasa el worker al conectar
    int socket_dispatch;     //socket para EJECUTAR_QUERY
    int socket_interrupt;    //socket para DESALOJAR_QUERY y AVISO_FINALIZACION
    bool ocupado;            //true si está ejecutando una query
    uint32_t query_id;       //id de la query que está corriendo o -1
} t_worker;

typedef struct {
    //int id;            //lo asigna el master al conectar
    int fd;            //socket con ese qc
    bool conectado;    //estado actual
}t_qc;

typedef struct{
    uint32_t query_id;      //lo asigna el master y es autoincremental
    int qc_socket;     //socket del QC que disparó la query
    int prioridad;     // 0 es la mas alta
    estado_t estado;        //NEW ->READY -> EXEC -> EXIT
    char *path;        //path del archivo .query
    int pc;            //proxima linea del .query (para desalojos)
    int worker_id;     //worker que está ejecutando la query (-1 si no está asignada)
}query_t;              //sería como el PCB

//listas

extern t_list* lista_ready;
extern t_list* lista_exec;
extern t_list* lista_exit;
extern t_list* workers_conectados;

//funciones

uint32_t asignar_query_id();
bool _misma_query(void* elem);
bool _mismo_worker(void* elem);
bool _worker_ejecutando_query(void* elem);

// Funciones de desconexión (implementadas en conexiones-master.c)
void manejar_desconexion_qc(query_t* query, int qc_socket);
void manejar_desconexion_worker(t_worker* worker, int worker_socket);


#endif
