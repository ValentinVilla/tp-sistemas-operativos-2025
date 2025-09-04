#include "conexiones-master.h"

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

            // lo agreamos a la lista de READY
            // agregar mutex!
            list_add(lista_ready, query);

            /* Al momento de que se seleccione un Worker, la Query pasará del estado READY al estado EXEC,
            y se procederá a esperar los mensajes de lectura recibidos para ser reenviados al Query
            Control, o eventualmente el resultado final de la ejecución.*/

            log_info(master_logger, "Handshake recibido de Query Control con socket %d", socket);

            log_info(master_logger, "Archivo Query: %s", archivo_query);
            log_info(master_logger, "Prioridad: %d", prioridad);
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
            worker->query_id = NULL;
            worker->socket_fd = socket;
        

            log_info(master_logger, "Handshake recibido de Worker nro:%d con socket %d",identificador,socket);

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