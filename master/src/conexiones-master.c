#include "conexiones-master.h"
#include "planificacion.h"

void esperar_conexion()
{
    log_info(master_logger, "ESPERANDO COMUNICACION");

    while (1)
    {

        int socket = accept(socket_servidor, NULL, NULL);
        if (socket == -1)
        {
            log_error(master_logger, "Error al aceptar conexión");
            continue;
        }

        log_info(master_logger, "## Modulo Conectado - FD: <%d>", socket);

        pthread_t thread;

        if (pthread_create(&thread, NULL, (void *)atender_conexion, (void *)(intptr_t)socket))
        {
            log_error(master_logger, "Error al crear hilo para el modulo");
            close(socket);
        }
        else
        {
            pthread_detach(thread);
        }
    }
}

void atender_conexion(int socket)
{
    op_code cop;
    t_buffer *un_buffer;
    t_qc *QC = NULL;
    query_t *query = NULL;
    t_worker *worker = NULL;

    log_info(master_logger, "Atendiendo modulo en socket %d", socket);

    while (1)
    {
        if (recv(socket, &cop, sizeof(op_code), 0) <= 0)
        {
            

            if (QC != NULL)
            {
                log_info(master_logger, "Query control desconectado. Socket: %d", socket);
                manejar_desconexion_qc(query, socket);
            }
            else if (worker != NULL)
            {
                log_info(master_logger, "## Se desconecta el Worker <WORKER_ID> - Se finaliza la Query <QUERY_ID> - Cantidad total de Workers: <CANTIDAD>");
               // manejar_desconexion_worker(worker, socket);
            }

            break;
        }

        log_info(master_logger, "Código de operación recibido del Query Control: %d", cop);

        switch (cop)
        {
        case HANDSHAKE_QC:
        {
            un_buffer = recv_buffer(socket);

            // para probar que llegue todo bien
            char *archivo_query = extraer_string_de_buffer(un_buffer);
            int prioridad = extraer_int_de_buffer(un_buffer);

            if (!un_buffer)
            {
                log_error(master_logger, "Error al recibir buffer HANDSHAKE del Query Control");
                break;
            }
            QC = malloc(sizeof(t_qc));
            //QC->id proximamente
            QC->conectado = true;
            QC->fd = socket;

            query = malloc(sizeof(query_t));
            query->query_id = asignar_query_id();
            query->path = archivo_query;
            query->prioridad = prioridad;
            query->estado = READY;

            // Agregar a la lista de READY con mutex
            pthread_mutex_lock(&mx_ready);
            list_add(lista_ready, query);
            pthread_mutex_unlock(&mx_ready);
            
            // Obtener cantidad de workers para el log
            pthread_mutex_lock(&mx_workers);
            int cant_workers = list_size(workers_conectados);
            pthread_mutex_unlock(&mx_workers);

            log_info(master_logger, "## Se conecta un Query Control para ejecutar la Query %s con prioridad %d - Id asignado: %d. Nivel multiprocesamiento %d", 
                     archivo_query, prioridad, query->query_id, cant_workers);

            // Intentar planificar inmediatamente
            if (strcmp(ALGORITMO_PLANIFICACION, "FIFO") == 0) {
                planificar_fifo();
            }
            free(un_buffer);
            break;
        }
        case HANDSHAKE_WORKER:
        {
             un_buffer = recv_buffer(socket);

            // para probar que llegue todo bien
            char *archivo_worker = extraer_string_de_buffer(un_buffer);
            int identificador = extraer_int_de_buffer(un_buffer);

            if (!un_buffer)
            {
                log_error(master_logger, "Error al recibir buffer HANDSHAKE del Worker");
                break;
            }
            worker = malloc(sizeof(t_worker));
            worker->id = identificador;
            worker->ocupado = false;
            worker->query_id = -1;  // -1 indica que no tiene query asignada
            worker->socket_fd = socket;
            
            // Agregar worker a la lista
            pthread_mutex_lock(&mx_workers);
            list_add(workers_conectados, worker);
            int cant_workers = list_size(workers_conectados);
            pthread_mutex_unlock(&mx_workers);

            log_info(master_logger, "## Se conecta el Worker %d - Cantidad total de Workers: %d", identificador, cant_workers);

            // Intentar planificar queries pendientes cuando se conecta un nuevo worker
            if (strcmp(ALGORITMO_PLANIFICACION, "FIFO") == 0) {
                planificar_fifo();
            }

            log_info(master_logger, "Archivo Worker: %s", archivo_worker);
            log_info(master_logger, "Identificador: %d", identificador);
            free(un_buffer);
            break;
        }
        default:
            log_warning(master_logger, "Mensaje desconocido de conexion. Socket: %d", socket);
            break;
        }
    }


    close(socket);
    return;
}