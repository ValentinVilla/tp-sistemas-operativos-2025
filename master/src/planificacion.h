#ifndef PLANIFICACION_H_
#define PLANIFICACION_H_

#include "gestor_master.h"

// Funciones de planificación
void planificar_fifo();
t_worker* buscar_worker_libre();
void asignar_query_a_worker(query_t* query, t_worker* worker);

// Funciones para algoritmo de prioridades (futuro)
void planificar_prioridades();

#endif