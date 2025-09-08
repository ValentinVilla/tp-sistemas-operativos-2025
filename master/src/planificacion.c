#include "planificacion.h"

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
    add_int_to_buffer(buffer, 0); // PC inicial = 0
    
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

// Planificador de prioridades (para implementar en el futuro)
void planificar_prioridades() {
    // TODO: Implementar algoritmo de prioridades con desalojo
    log_warning(master_logger, "Algoritmo de prioridades no implementado aún");
}