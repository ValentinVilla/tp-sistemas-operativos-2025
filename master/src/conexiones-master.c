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
                manejar_desconexion_worker(worker, socket);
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
            // QC->id proximamente
            QC->conectado = true;
            QC->fd = socket;

            query = malloc(sizeof(query_t));
            query->query_id = asignar_query_id();
            query->path = archivo_query;
            query->prioridad = prioridad;
            query->estado = READY;
            query->pc = 0;         // PC inicial
            query->worker_id = -1; // Sin worker asignado
            query->qc_socket = socket;

            // Agregar a la lista de READY con mutex
            pthread_mutex_lock(&mx_ready);
            list_add(lista_ready, query);
            pthread_mutex_unlock(&mx_ready);

            // Obtener cantidad de workers para el log
            pthread_mutex_lock(&mx_workers);
            int cant_workers = list_size(workers_conectados);
            pthread_mutex_unlock(&mx_workers);

            log_info(master_logger, "## Se conecta un Query Control para ejecutar la Query <%s> con prioridad <%d> - Id asignado: <%d>. Nivel multiprocesamiento <%d>",
                     archivo_query, prioridad, query->query_id, cant_workers);

            // Intentar planificar inmediatamente según algoritmo
            if (strcmp(ALGORITMO_PLANIFICACION, "FIFO") == 0)
            {
                planificar_fifo();
            }
            else if (strcmp(ALGORITMO_PLANIFICACION, "PRIORIDADES") == 0)
            {
                planificar_prioridades();
            }
            free(un_buffer);
            break;
        }
        case HANDSHAKE_WORKER: // Mantener para compatibilidad
        case HANDSHAKE_WORKER_DISPATCH:
        {
            un_buffer = recv_buffer(socket);

            char *archivo_worker = extraer_string_de_buffer(un_buffer);
            int identificador = extraer_int_de_buffer(un_buffer);

            if (!un_buffer)
            {
                log_error(master_logger, "Error al recibir buffer HANDSHAKE_DISPATCH del Worker");
                break;
            }

            // Buscar si ya existe un worker con este ID (puede ser el stub de INTERRUPT)
            pthread_mutex_lock(&mx_workers);
            t_worker *worker_existente = NULL;

            for (int i = 0; i < list_size(workers_conectados); i++)
            {
                t_worker *w = list_get(workers_conectados, i);
                if (w->id == identificador)
                {
                    worker_existente = w;
                    break;
                }
            }

            if (worker_existente != NULL)
            {
                // Caso 1: El Worker existe (fue creado por DISPATCH o INTERRUPT)
                worker_existente->socket_dispatch = socket;
                worker = worker_existente;

                int cant_workers = list_size(workers_conectados);
                pthread_mutex_unlock(&mx_workers);

                log_info(master_logger, "## Socket DISPATCH conectado para Worker %d", identificador);

                // Si el socket INTERRUPT ya llegó, la conexión está completa.
                if (worker_existente->socket_interrupt != -1)
                {
                    log_info(master_logger, "## Conexión completa para Worker %d. Intentando planificar.", identificador);

                    // Intentar planificar nuevas queries (solo si ambos sockets están listos)
                    if (strcmp(ALGORITMO_PLANIFICACION, "FIFO") == 0)
                    {
                        planificar_fifo();
                    }
                    else if (strcmp(ALGORITMO_PLANIFICACION, "PRIORIDADES") == 0)
                    {
                        planificar_prioridades();
                    }
                }
                else
                {
                    log_info(master_logger, "## Worker %d: Socket DISPATCH conectado. Esperando INTERRUPT...", identificador);
                }
            }
            else
            {
                // Caso 2: Es la primera conexión y llegó DISPATCH primero (crea el stub)
                worker = malloc(sizeof(t_worker));
                worker->id = identificador;
                worker->ocupado = false;
                worker->query_id = -1;
                worker->socket_dispatch = socket;
                worker->socket_interrupt = -1; // Esperando conexión INTERRUPT

                list_add(workers_conectados, worker);
                int cant_workers = list_size(workers_conectados);
                pthread_mutex_unlock(&mx_workers);

                log_info(master_logger, "Worker %d (Dispatch) conectado. Esperando conexión Interrupt. Total Workers: %d",
                         identificador, cant_workers);
            }
            free(un_buffer);
            break;
        }
        case HANDSHAKE_WORKER_INTERRUPT:
        {
            un_buffer = recv_buffer(socket);

            char *archivo_worker = extraer_string_de_buffer(un_buffer);
            int identificador = extraer_int_de_buffer(un_buffer);

            if (!un_buffer)
            {
                log_error(master_logger, "Error al recibir buffer HANDSHAKE_INTERRUPT del Worker");
                break;
            }

            // Buscar el worker por ID
            pthread_mutex_lock(&mx_workers);
            t_worker *worker_existente = NULL;

            for (int i = 0; i < list_size(workers_conectados); i++)
            {
                t_worker *w = list_get(workers_conectados, i);
                if (w->id == identificador)
                {
                    worker_existente = w;
                    break;
                }
            }

            if (worker_existente != NULL)
            {
                // Caso 1: DISPATCH ya llegó (o el Worker ya existía)
                worker_existente->socket_interrupt = socket;
                worker = worker_existente;

                int cant_workers = list_size(workers_conectados);
                pthread_mutex_unlock(&mx_workers);

                log_info(master_logger, "## Socket INTERRUPT conectado para Worker %d - Total Workers: %d", identificador, cant_workers);

                // Intentar planificar solo si el DISPATCH ya está conectado
                if (worker_existente->socket_dispatch != -1)
                {
                    if (strcmp(ALGORITMO_PLANIFICACION, "FIFO") == 0)
                    {
                        planificar_fifo();
                    }
                    else if (strcmp(ALGORITMO_PLANIFICACION, "PRIORIDADES") == 0)
                    {
                        planificar_prioridades();
                    }
                }
            }
            else
            {
                // Caso 2: DISPATCH AÚN NO LLEGÓ (Crea el stub temporalmente)
                worker = malloc(sizeof(t_worker));
                worker->id = identificador;
                worker->ocupado = false;
                worker->query_id = -1;
                worker->socket_dispatch = -1;      // Esperando DISPATCH
                worker->socket_interrupt = socket; // Asignar este socket

                list_add(workers_conectados, worker);

                log_info(master_logger, "Worker %d (Interrupt) conectado antes que Dispatch. Esperando conexión Dispatch...", identificador);
                pthread_mutex_unlock(&mx_workers);
            }

            free(un_buffer);
            return;
        }
        case MENSAJE_LECTURA:
        {
            un_buffer = recv_buffer(socket);

            if (!un_buffer)
            {
                log_error(master_logger, "Error al recibir buffer MENSAJE_LECTURA del Worker");
                break;
            }

            // Extraer datos del mensaje de lectura
            uint32_t query_id = extraer_uint32_de_buffer(un_buffer);
            char *file_tag = extraer_string_de_buffer(un_buffer);
            char *mensaje_lectura = extraer_string_de_buffer(un_buffer);
            // Buscar la query en EXEC para obtener el socket del QC
            pthread_mutex_lock(&mx_exec);
            query_t *query = NULL;

            for (int i = 0; i < list_size(lista_exec); i++)
            {
                query_t *q = list_get(lista_exec, i);
                if (q->query_id == query_id)
                {
                    query = q;
                    break;
                }
            }
            pthread_mutex_unlock(&mx_exec);

            // Buscar en ready por si está ahí
            if (query == NULL)
            {
                pthread_mutex_lock(&mx_ready);
                for (int i = 0; i < list_size(lista_ready); i++)
                {
                    query_t *q = list_get(lista_ready, i);
                    if (q->query_id == query_id)
                    {
                        query = q;
                        break;
                    }
                }
                pthread_mutex_unlock(&mx_ready);
            }

            if (query != NULL && worker != NULL)
            {
                // Reenviar el mensaje de lectura al Query Control
                t_buffer *buffer_reenvio = crear_buffer();
                add_uint32_to_buffer(buffer_reenvio, query_id);
                add_string_to_buffer(buffer_reenvio, file_tag);
                add_string_to_buffer(buffer_reenvio, mensaje_lectura);

                t_paquete *paquete_reenvio = crear_paquete(MENSAJE_LECTURA, buffer_reenvio);
                enviar_paquete(paquete_reenvio, query->qc_socket);

                log_info(master_logger, "## Se envía un mensaje de lectura de la Query <%d> en el Worker <%d> al Query Control",
                         query_id, worker->id);

                free(buffer_reenvio);
                free(paquete_reenvio);
            }
            else
            {
                log_error(master_logger, "No se pudo encontrar la query %d o el worker para reenviar mensaje de lectura", query_id);
            }

            free(mensaje_lectura);
            free(un_buffer);
            break;
        }
        case QUERY_TERMINADA:
        {
            un_buffer = recv_buffer(socket);

            if (!un_buffer)
            {
                log_error(master_logger, "Error al recibir buffer QUERY_TERMINADA del Worker");
                break;
            }

            // Extraer datos de la query terminada
            uint32_t query_id = extraer_uint32_de_buffer(un_buffer);
            char *resultado = extraer_string_de_buffer(un_buffer);

            // Buscar la query en EXEC
            pthread_mutex_lock(&mx_exec);
            query_t *query = NULL;

            for (int i = 0; i < list_size(lista_exec); i++)
            {
                query_t *q = list_get(lista_exec, i);
                if (q->query_id == query_id)
                {
                    query = q;
                    break;
                }
            }

            if (query != NULL)
            {
                // Sacar query de EXEC
                query_id_to_remove = query_id;
                list_remove_by_condition(lista_exec, _misma_query);
                pthread_mutex_unlock(&mx_exec);

                // Notificar al Query Control
                t_buffer *buffer_resultado = crear_buffer();
                add_uint32_to_buffer(buffer_resultado, query_id);
                add_string_to_buffer(buffer_resultado, resultado);

                t_paquete *paquete_resultado = crear_paquete(QUERY_TERMINADA, buffer_resultado);
                enviar_paquete(paquete_resultado, query->qc_socket);

                // Liberar worker
                if (worker != NULL)
                {
                    worker->ocupado = false;
                    worker->query_id = -1;

                    log_info(master_logger, "## Se terminó la Query <%d> en el Worker <%d>",
                             query_id, worker->id);
                }

                // Mover query a EXIT
                query->estado = EXIT;
                pthread_mutex_lock(&mx_exit);
                list_add(lista_exit, query);
                pthread_mutex_unlock(&mx_exit);

                // Intentar planificar nuevas queries
                if (strcmp(ALGORITMO_PLANIFICACION, "FIFO") == 0)
                {
                    planificar_fifo();
                }
                else if (strcmp(ALGORITMO_PLANIFICACION, "PRIORIDADES") == 0)
                {
                    planificar_prioridades();
                }

                free(buffer_resultado);
                free(paquete_resultado);
            }
            else
            {
                pthread_mutex_unlock(&mx_exec);
                log_error(master_logger, "No se pudo encontrar la query %d para finalizar", query_id);
            }

            free(resultado);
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
                 "Se finaliza la Query <%d> con prioridad <%d>. "
                 "Nivel multiprocesamiento <%d>",
                 query->query_id, query->prioridad, cant_workers);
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
            enviar_paquete(un_paquete, w->socket_interrupt); // Usar socket INTERRUPT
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
                     "Se finaliza la Query <%d> con prioridad <%d>. "
                     "Nivel multiprocesamiento <%d>",
                     query->query_id, query->prioridad, cant_workers);
        }
        else
        {
            log_error(master_logger, "No se encontro un worker asociado a la query de ID: %d", query->query_id);
        }
    }
}

void manejar_desconexion_worker(t_worker *worker, int worker_socket)
{
    if (worker == NULL)
        return;

    pthread_mutex_lock(&mx_workers);

    // Marcar el socket desconectado como -1
    if (worker->socket_dispatch == worker_socket)
    {
        worker->socket_dispatch = -1;
    }
    else if (worker->socket_interrupt == worker_socket)
    {
        worker->socket_interrupt = -1;
    }

    // Solo liberar el worker si AMBOS sockets están desconectados
    bool ambos_desconectados = (worker->socket_dispatch == -1 && worker->socket_interrupt == -1);

    if (!ambos_desconectados)
    {
        // Aún queda un socket conectado, no hacer nada más
        pthread_mutex_unlock(&mx_workers);
        log_info(master_logger, "Worker %d: Un socket se desconectó, esperando el otro", worker->id);
        return;
    }

    // Ambos sockets desconectados, proceder a limpiar
    pthread_mutex_unlock(&mx_workers);

    // Si el worker tenía una query ejecutándose
    if (worker->ocupado && worker->query_id != -1)
    {
        // Buscar la query en la lista EXEC
        pthread_mutex_lock(&mx_exec);
        query_id_to_remove = worker->query_id;
        query_t *query = list_find(lista_exec, _misma_query);
        if (query != NULL)
        {
            list_remove_by_condition(lista_exec, _misma_query);
        }
        pthread_mutex_unlock(&mx_exec);

        if (query != NULL)
        {
            // Notificar al Query Control sobre la finalización por error
            t_buffer *buffer_aviso = crear_buffer();
            add_uint32_to_buffer(buffer_aviso, query->query_id);

            t_paquete *paquete_aviso = crear_paquete(AVISO_FINALIZACION, buffer_aviso);
            enviar_paquete(paquete_aviso, query->qc_socket);

            // Mover query a EXIT con error
            query->estado = EXIT;
            pthread_mutex_lock(&mx_exit);
            list_add(lista_exit, query);
            pthread_mutex_unlock(&mx_exit);

            free(buffer_aviso);
            free(paquete_aviso);
        }
    }

    // Remover worker de la lista
    pthread_mutex_lock(&mx_workers);
    worker_id_to_remove = worker->id;
    list_remove_by_condition(workers_conectados, _mismo_worker);
    int cant_workers = list_size(workers_conectados);
    pthread_mutex_unlock(&mx_workers);

    log_info(master_logger, "## Se desconecta el Worker <%d> - Se finaliza la Query <%d> - Cantidad total de Workers: <%d>",
             worker->id, worker->query_id, cant_workers);

    // Liberar memoria del workers
    free(worker);
}
