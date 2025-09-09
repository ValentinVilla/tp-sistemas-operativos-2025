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
int worker_id_to_remove;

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

