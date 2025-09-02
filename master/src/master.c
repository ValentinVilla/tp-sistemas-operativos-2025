#include "master.h"

void server_escuchar_query_control()
{
    while (1)
    {
        int query_socket = esperar_cliente(master_logger, "Master Server Query Controls", PUERTO_ESCUCHA);
        if (query_socket != -1)
        {
            int *socket_cliente_ptr = malloc(sizeof(int));
            *socket_cliente_ptr = query_socket;

            pthread_t hilo;

            if (pthread_create(&hilo, NULL, atender_master_query_control, socket_cliente_ptr) != 0)
            {
                log_error(master_logger, "Error al crear hilo para Query Control");
                close(query_socket);
                free(socket_cliente_ptr);
                continue;
            }
            pthread_detach(hilo);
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

    pthread_t hilo_servidor;
    if (pthread_create(&hilo_servidor, NULL, (void *)server_escuchar_query_control, NULL) != 0)
    {
        perror("Error al crear hilo del servidor");
        return 1;
    }

    pthread_join(hilo_servidor, NULL);
    return 0;
}