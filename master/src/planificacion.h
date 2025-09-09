#ifndef PLANIFICACION_H_
#define PLANIFICACION_H_

#include "gestor_master.h"

// Funciones de planificación
void planificar_fifo();
t_worker* buscar_worker_libre();
void asignar_query_a_worker(query_t* query, t_worker* worker);

// Funciones para algoritmo de prioridades
void planificar_prioridades();
query_t* buscar_query_mayor_prioridad();
t_worker* buscar_worker_menor_prioridad();
void desalojar_query(t_worker* worker, query_t* nueva_query);
bool debe_desalojar(query_t* nueva_query, query_t* query_ejecutando);

// Funciones para aging
void* hilo_aging(void* args);
void aplicar_aging();

#endif