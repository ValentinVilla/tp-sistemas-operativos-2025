#include "gestor_master.h"

t_log *master_logger;
t_config *master_config;
int socket_servidor;

char *PUERTO_ESCUCHA;
char *ALGORITMO_PLANIFICACION;
char *TIEMPO_AGING;
char *LOG_LEVEL;

// mutex de id query (incremental)
uint32_t query_next_id = 0; // arranca en 0
pthread_mutex_t query_id_mtx = PTHREAD_MUTEX_INITIALIZER;

// mutex de listas ready, exec, exit
pthread_mutex_t mx_exec = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mx_ready = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mx_exit = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mx_workers = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mx_query_id = PTHREAD_MUTEX_INITIALIZER;

t_list *lista_ready;
t_list *lista_exec;
t_list *lista_exit;
t_list *workers_conectados;

uint32_t asignar_query_id()
{
    pthread_mutex_lock(&mx_query_id);
    uint32_t id = query_next_id;       // devuelve el actual
    query_next_id = query_next_id + 1; // siguiente (overflow natural a 0)
    pthread_mutex_unlock(&mx_query_id);
    return id;
}

uint32_t query_id_to_remove;
uint32_t query_id_to_remove1;
static int worker_id_to_remove;

bool _misma_query(void *elem)
{
    query_t *q = elem;
    return q->query_id == query_id_to_remove;
}

bool _worker_ejecutando_query(void *elem)
{
    t_worker *w = (t_worker *)elem;
    return (w->query_id == query_id_to_remove1);
}

bool _mismo_worker(void *elem)
{
    t_worker *w = (t_worker *)elem;
    return w->id == worker_id_to_remove;
}


void manejar_desconexion_qc(query_t *query, int qc_socket)
{
    if (query == NULL)
        return;
    if (query->estado == READY)
    {

        pthread_mutex_lock(&mx_ready);
        query_id_to_remove = query->query_id;
        list_remove_by_condition(lista_ready, _misma_query);
        pthread_mutex_unlock(&mx_ready);

        query->estado = EXIT;

        pthread_mutex_lock(&mx_exit);
        list_add(lista_exit, query);
        pthread_mutex_unlock(&mx_exit);

        int cant_workers;
        pthread_mutex_lock(&mx_workers);
        cant_workers = list_size(workers_conectados);
        pthread_mutex_unlock(&mx_workers);

        log_info(master_logger,
                 "## Se desconecta un Query Control. "
                 "Se finaliza la Query %d con prioridad %d. "
                 "Nivel multiprocesamiento %d",
                 query->query_id, query->prioridad, cant_workers);

        /* int size = list_size(lista_exit);
         for (int i = 0; i < size; i++)
         {
             query_t *q = list_get(lista_exit, i);
             log_info(master_logger, "Lista exit posicion %d: %d", i, q->query_id);
         }*/
    }
    else if (query->estado == EXEC)
    {
        // Buscamos el Worker
        pthread_mutex_lock(&mx_workers);
        query_id_to_remove1 = query->query_id;
        t_worker *w = list_find(workers_conectados, _worker_ejecutando_query);
        pthread_mutex_unlock(&mx_workers);

        if (w != NULL)
        {
            t_buffer *un_buffer = crear_buffer();
            add_int_to_buffer(un_buffer, query->query_id);
            t_paquete *un_paquete = crear_paquete(AVISO_FINALIZACION, un_buffer);
            enviar_paquete(un_paquete, w->socket_fd);
            free(un_buffer);
            free(un_paquete);
            
            // Liberar worker
            w->ocupado = false;
            w->query_id = -1;

            // Sacar de EXEC
            pthread_mutex_lock(&mx_exec);
            query_id_to_remove = query->query_id;
            list_remove_by_condition(lista_exec, _misma_query);
            pthread_mutex_unlock(&mx_exec);

            // Pasar a EXIT
            query->estado = EXIT;
            pthread_mutex_lock(&mx_exit);
            list_add(lista_exit, query);
            pthread_mutex_unlock(&mx_exit);

            
            int cant_workers;
            pthread_mutex_lock(&mx_workers);
            cant_workers = list_size(workers_conectados);
            pthread_mutex_unlock(&mx_workers);

            log_info(master_logger,
                     "## Se desconecta un Query Control. "
                     "Se finaliza la Query %d con prioridad %d. "
                     "Nivel multiprocesamiento %d",
                     query->query_id, query->prioridad, cant_workers);
        }
        else
        {
            log_error(master_logger, "No se encontro un worker asociado a la query de ID: %d", query->query_id);
        }
    }
}

void manejar_desconexion_worker(t_worker* worker, int worker_socket) {
    if (worker == NULL) return;
    
    // Si el worker tenía una query ejecutándose
    if (worker->ocupado && worker->query_id != -1) {
        // Buscar la query en la lista EXEC
        pthread_mutex_lock(&mx_exec);
        query_id_to_remove = worker->query_id;
        query_t* query = list_find(lista_exec, _misma_query);
        if (query != NULL) {
            list_remove_by_condition(lista_exec, _misma_query);
        }
        pthread_mutex_unlock(&mx_exec);
        
        if (query != NULL) {
            // Mover query a EXIT con error
            query->estado = EXIT;
            pthread_mutex_lock(&mx_exit);
            list_add(lista_exit, query);
            pthread_mutex_unlock(&mx_exit);
        }
    }
    
    // Remover worker de la lista
    pthread_mutex_lock(&mx_workers);
    worker_id_to_remove = worker->id;
    list_remove_by_condition(workers_conectados, _mismo_worker);
    int cant_workers = list_size(workers_conectados);
    pthread_mutex_unlock(&mx_workers);
    
    log_info(master_logger, "## Se desconecta el Worker %d - Se finaliza la Query %d - Cantidad total de Workers: %d", 
             worker->id, worker->query_id, cant_workers);
    
    // Liberar memoria del worker
    free(worker);
}
