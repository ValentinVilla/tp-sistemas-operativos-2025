#include "planificacion.h"
#include <unistd.h>

// Función para buscar un worker libre
t_worker* buscar_worker_libre() {
    pthread_mutex_lock(&mx_workers);
    
    for (int i = 0; i < list_size(workers_conectados); i++) {
        t_worker* worker = list_get(workers_conectados, i);
        if (!worker->ocupado) {
            pthread_mutex_unlock(&mx_workers);
            return worker;
        }
    }
    
    pthread_mutex_unlock(&mx_workers);
    return NULL;
}

// Función para asignar una query a un worker
void asignar_query_a_worker(query_t* query, t_worker* worker) {
    // Marcar worker como ocupado
    worker->ocupado = true;
    worker->query_id = query->query_id;
    
    // Asignar worker_id a la query
    query->worker_id = worker->id;
    
    // Cambiar estado de query a EXEC
    query->estado = EXEC;
    
    // Mover query de READY a EXEC
    pthread_mutex_lock(&mx_ready);
    query_id_to_remove = query->query_id;
    list_remove_by_condition(lista_ready, _misma_query);
    pthread_mutex_unlock(&mx_ready);
    
    pthread_mutex_lock(&mx_exec);
    list_add(lista_exec, query);
    pthread_mutex_unlock(&mx_exec);
    
    // Enviar query al worker
    t_buffer* buffer = crear_buffer();
    add_int_to_buffer(buffer, query->query_id);
    add_string_to_buffer(buffer, query->path);
    add_int_to_buffer(buffer, query->pc); // Usar PC real (0 para nuevas, valor guardado para reanudadas)
    
    t_paquete* paquete = crear_paquete(EJECUTAR_QUERY, buffer);
    enviar_paquete(paquete, worker->socket_fd);
    
    log_info(master_logger, "## Se envía la Query %d al Worker %d", query->query_id, worker->id);
    
    free(buffer);
    free(paquete);
}

// Planificador FIFO
void planificar_fifo() {
    pthread_mutex_lock(&mx_ready);
    
    while (list_size(lista_ready) > 0) {
        t_worker* worker_libre = buscar_worker_libre();
        
        if (worker_libre == NULL) {
            break; // No hay workers libres
        }
        
        // Tomar la primera query de la cola (FIFO)
        query_t* query = list_get(lista_ready, 0);
        
        pthread_mutex_unlock(&mx_ready);
        asignar_query_a_worker(query, worker_libre);
        pthread_mutex_lock(&mx_ready);
    }
    
    pthread_mutex_unlock(&mx_ready);
}

// Buscar query con mayor prioridad (menor número = mayor prioridad)
query_t* buscar_query_mayor_prioridad() {
    pthread_mutex_lock(&mx_ready);
    
    if (list_size(lista_ready) == 0) {
        pthread_mutex_unlock(&mx_ready);
        return NULL;
    }
    
    query_t* query_mayor_prioridad = list_get(lista_ready, 0);
    
    for (int i = 1; i < list_size(lista_ready); i++) {
        query_t* query = list_get(lista_ready, i);
        if (query->prioridad < query_mayor_prioridad->prioridad) {
            query_mayor_prioridad = query;
        }
    }
    
    pthread_mutex_unlock(&mx_ready);
    return query_mayor_prioridad;
}

// Buscar worker ejecutando query de menor prioridad
t_worker* buscar_worker_menor_prioridad() {
    pthread_mutex_lock(&mx_workers);
    pthread_mutex_lock(&mx_exec);
    
    log_info(master_logger, "DEBUG: Buscando worker con menor prioridad. Workers: %d, Queries EXEC: %d", 
             list_size(workers_conectados), list_size(lista_exec));
    
    t_worker* worker_menor_prioridad = NULL;
    query_t* query_menor_prioridad = NULL;
    
    for (int i = 0; i < list_size(workers_conectados); i++) {
        t_worker* worker = list_get(workers_conectados, i);
        
        log_info(master_logger, "DEBUG: Worker %d - ocupado: %s, query_id: %d", 
                 worker->id, worker->ocupado ? "SI" : "NO", worker->query_id);
        
        if (worker->ocupado) {
            // Buscar la query que está ejecutando
            for (int j = 0; j < list_size(lista_exec); j++) {
                query_t* query = list_get(lista_exec, j);
                log_info(master_logger, "DEBUG: Query %d - worker_id: %d, prioridad: %d", 
                         query->query_id, query->worker_id, query->prioridad);
                         
                if (query->worker_id == worker->id) {
                    log_info(master_logger, "DEBUG: Match! Worker %d ejecuta Query %d (prio %d)", 
                             worker->id, query->query_id, query->prioridad);
                             
                    if (query_menor_prioridad == NULL || query->prioridad > query_menor_prioridad->prioridad) {
                        log_info(master_logger, "DEBUG: Nueva peor prioridad: Query %d (prio %d)", 
                                 query->query_id, query->prioridad);
                        query_menor_prioridad = query;
                        worker_menor_prioridad = worker;
                    }
                    break;
                }
            }
        }
    }
    
    if (worker_menor_prioridad != NULL) {
        log_info(master_logger, "DEBUG: Worker con menor prioridad: %d (Query %d, prio %d)", 
                 worker_menor_prioridad->id, query_menor_prioridad->query_id, query_menor_prioridad->prioridad);
    } else {
        log_info(master_logger, "DEBUG: No se encontró worker con menor prioridad");
    }
    
    pthread_mutex_unlock(&mx_exec);
    pthread_mutex_unlock(&mx_workers);
    
    return worker_menor_prioridad;
}

// Verificar si debe desalojar
bool debe_desalojar(query_t* nueva_query, query_t* query_ejecutando) {
    return nueva_query->prioridad < query_ejecutando->prioridad; // menor número = mayor prioridad
}

// Desalojar una query de un worker
void desalojar_query(t_worker* worker, query_t* nueva_query) {
    // Buscar la query que está ejecutando el worker
    pthread_mutex_lock(&mx_exec);
    query_t* query_desalojada = NULL;
    
    for (int i = 0; i < list_size(lista_exec); i++) {
        query_t* query = list_get(lista_exec, i);
        if (query->worker_id == worker->id) {
            query_desalojada = query;
            break;
        }
    }
    
    if (query_desalojada != NULL) {
        // Solicitar PC al worker antes de desalojar
        t_buffer* buffer = crear_buffer();
        add_int_to_buffer(buffer, query_desalojada->query_id);
        
        t_paquete* paquete = crear_paquete(DESALOJAR_QUERY, buffer);
        enviar_paquete(paquete, worker->socket_fd);
        
        // Esperar respuesta del worker con el PC
        op_code respuesta;
        if (recv(worker->socket_fd, &respuesta, sizeof(op_code), 0) > 0 && respuesta == RESPUESTA_DESALOJO) {
            t_buffer* buffer_respuesta = recv_buffer(worker->socket_fd);
            int pc_actual = extraer_int_de_buffer(buffer_respuesta);
            query_desalojada->pc = pc_actual;
            free(buffer_respuesta);
        } else {
            // Si no recibe respuesta, mantener PC actual
            log_warning(master_logger, "No se recibió PC del worker %d para query %d, manteniendo PC actual", 
                       worker->id, query_desalojada->query_id);
        }
        
        // Sacar query de EXEC
        query_id_to_remove = query_desalojada->query_id;
        list_remove_by_condition(lista_exec, _misma_query);
        
        // Volver a READY con PC guardado
        query_desalojada->estado = READY;
        query_desalojada->worker_id = -1;
        
        pthread_mutex_unlock(&mx_exec);
        
        pthread_mutex_lock(&mx_ready);
        list_add(lista_ready, query_desalojada);
        pthread_mutex_unlock(&mx_ready);
        
        // Liberar worker
        worker->ocupado = false;
        worker->query_id = -1;
        
        // Asignar nueva query
        nueva_query->worker_id = worker->id;
        asignar_query_a_worker(nueva_query, worker);
        
        log_info(master_logger, "## Se desaloja la Query %d (%d) y comienza a ejecutar la Query %d (%d) en el Worker %d",
                 query_desalojada->query_id, query_desalojada->prioridad,
                 nueva_query->query_id, nueva_query->prioridad, worker->id);
        
        free(buffer);
        free(paquete);
    } else {
        pthread_mutex_unlock(&mx_exec);
    }
}

// Planificador de prioridades
void planificar_prioridades() {
    log_info(master_logger, "DEBUG: ==> Iniciando planificar_prioridades()");
    
    while (true) {
        query_t* query_a_ejecutar = buscar_query_mayor_prioridad();
        
        if (query_a_ejecutar == NULL) {
            log_info(master_logger, "DEBUG: No hay queries en READY, terminando planificación");
            break; // No hay queries pendientes
        }
        
        log_info(master_logger, "DEBUG: Query candidata: %d (prio %d)", 
                 query_a_ejecutar->query_id, query_a_ejecutar->prioridad);
        
        t_worker* worker_libre = buscar_worker_libre();
        log_info(master_logger, "DEBUG: Worker libre encontrado: %s", 
                 worker_libre ? "SI" : "NO");
        
        if (worker_libre != NULL) {
            // Hay worker libre, asignar directamente
            query_a_ejecutar->worker_id = worker_libre->id;
            asignar_query_a_worker(query_a_ejecutar, worker_libre);
        } else {
            // No hay workers libres, verificar si puede desalojar
            log_info(master_logger, "DEBUG: No hay workers libres, buscando worker para desalojar");
            t_worker* worker_menor_prioridad = buscar_worker_menor_prioridad();
            
            if (worker_menor_prioridad != NULL) {
                log_info(master_logger, "DEBUG: Encontrado worker %d para posible desalojo", 
                         worker_menor_prioridad->id);
                         
                // Buscar la query que está ejecutando ese worker
                pthread_mutex_lock(&mx_exec);
                query_t* query_ejecutando = NULL;
                
                for (int i = 0; i < list_size(lista_exec); i++) {
                    query_t* query = list_get(lista_exec, i);
                    if (query->worker_id == worker_menor_prioridad->id) {
                        query_ejecutando = query;
                        break;
                    }
                }
                pthread_mutex_unlock(&mx_exec);
                
                if (query_ejecutando != NULL) {
                    log_info(master_logger, "DEBUG: Query ejecutándose: %d (prio %d)", 
                             query_ejecutando->query_id, query_ejecutando->prioridad);
                    
                    bool desalojar = debe_desalojar(query_a_ejecutar, query_ejecutando);
                    log_info(master_logger, "DEBUG: ¿Debe desalojar? %s (%d < %d)", 
                             desalojar ? "SI" : "NO", 
                             query_a_ejecutar->prioridad, query_ejecutando->prioridad);
                    
                    if (desalojar) {
                        log_info(master_logger, "DEBUG: Ejecutando desalojo...");
                        desalojar_query(worker_menor_prioridad, query_a_ejecutar);
                    } else {
                        log_info(master_logger, "DEBUG: No se puede desalojar, terminando planificación");
                        break; // No se puede desalojar, terminar planificación
                    }
                } else {
                    log_info(master_logger, "DEBUG: No se encontró query ejecutándose en worker %d", 
                             worker_menor_prioridad->id);
                    break;
                }
            } else {
                log_info(master_logger, "DEBUG: No hay workers disponibles para desalojar");
                break; // No hay workers disponibles
            }
        }
    }
}

// Hilo de aging
void* hilo_aging(void* args) {
    int tiempo_aging_ms = atoi(TIEMPO_AGING);
    
    // Si TIEMPO_AGING es 0, no hacer aging
    if (tiempo_aging_ms == 0) {
        return NULL;
    }
    
    while (true) {
        usleep(tiempo_aging_ms * 1000); // convertir ms a microsegundos
        aplicar_aging();
    }
    
    return NULL;
}

// Aplicar aging a todas las queries en READY
void aplicar_aging() {
    pthread_mutex_lock(&mx_ready);
    
    for (int i = 0; i < list_size(lista_ready); i++) {
        query_t* query = list_get(lista_ready, i);
        
        // Solo reducir prioridad si no es ya la máxima (0)
        if (query->prioridad > 0) {
            int prioridad_anterior = query->prioridad;
            query->prioridad--;
            
            log_info(master_logger, "##%d Cambio de prioridad: %d - %d", 
                     query->query_id, prioridad_anterior, query->prioridad);
        }
    }
    
    pthread_mutex_unlock(&mx_ready);
    
    // Después del aging, intentar planificar si hay algoritmo de prioridades
    log_info(master_logger, "DEBUG: Algoritmo actual: '%s'", ALGORITMO_PLANIFICACION);
    if (strcmp(ALGORITMO_PLANIFICACION, "PRIORIDADES") == 0) {
        log_info(master_logger, "DEBUG: Llamando a planificar_prioridades() desde aging");
        planificar_prioridades();
        log_info(master_logger, "DEBUG: planificar_prioridades() terminó");
    } else {
        log_info(master_logger, "DEBUG: No es algoritmo PRIORIDADES, no se planifica");
    }
}