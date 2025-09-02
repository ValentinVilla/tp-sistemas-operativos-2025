#include "master.h"

void esperar_query()
{
    log_info(master_logger, "ESPERANDO COMUNICACION QUERY-CONTROL");

    while (1)
    {
        int query_socket = accept(socket_servidor, NULL, NULL);
        // TODO: Validacion de error?
        log_info(master_logger, "## Kernel Conectado - FD: <%d>", query_socket);

        pthread_t thread;
        if (pthread_create(&thread, NULL, atender_master_query_control, (void *)(intptr_t) (query_socket)))
        {
            log_error(master_logger, "Error al crear hilo para Kernel");
            close(query_socket); // Cierra el socket si no se pudo crear el hilo.
        }
        else
        {
            pthread_detach(thread);
        }
    }
}

void* atender_master_query_control(void* socket_ptr_arg)
{
    int *socket_ptr = (int *)socket_ptr_arg;
    int socket = *socket_ptr;
    free(socket_ptr);

    op_code cop;
    t_buffer *un_buffer;
    t_query *una_query = NULL;

    while (1)
    {
        if (recv(socket, &cop, sizeof(op_code), 0) <= 0)
        {
            log_info(master_logger, "Query Control desconectado. Socket: %d", socket);
            break;
        }

        log_info(master_logger, "Código de operación recibido del Query Control: %d", cop);

        switch (cop)
        {
        case HANDSHAKE:
        {
            un_buffer = recv_buffer(socket);
            if (!un_buffer)
            {
                log_error(master_logger, "Error al recibir buffer HANDSHAKE del Query Control");
                break;
            }

            una_query = malloc(sizeof(t_query));
            una_query->socket_fd = socket;

            // TODO falta inicializar el id de la query

            log_info(master_logger, "Handshake recibido de Query Control con socket %d", socket);
            free(un_buffer);
            break;
        }
        default:
            log_warning(master_logger, "Mensaje desconocido del Query Control. Socket: %d", socket);
            break;
        }
    }

    close(socket);
    pthread_exit(NULL);
    return NULL;
}

int main(int argc, char *argv[])
{
    iniciar_master("master.config");

    socket_servidor = iniciar_servidor(master_logger, "Master Server", PUERTO_ESCUCHA);

    pthread_t hilo_espera_query;

    pthread_create(&hilo_espera_query, NULL, (void *)esperar_query, NULL);
    pthread_join(hilo_espera_query,NULL);

    return 0;
}