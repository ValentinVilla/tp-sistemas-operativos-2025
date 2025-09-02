#include "gestor_master.h"
#include "inicializar_estructuras.h"

int main(int argc, char *argv[])
{
    iniciar_master("master.config");

    pthread_t hilo_servidor;
    if (pthread_create(&hilo_servidor, NULL, (void*)server_escuchar_worker, NULL) != 0) {
        perror("Error al crear hilo del servidor");
        return 1;
    }

    pthread_join(hilo_servidor, NULL); //o usamos detach si queresmo seguir haciedno alguna cosa en el main

    return 0;
}

void server_escuchar_worker(){
    while (1)
        {
            int worker_socket = esperar_cliente(master_logger, "Master Server", PUERTO_ESCUCHA);
    
            if (worker_socket != -1)
            {
                int* socket_cliente_ptr = malloc(sizeof(int)); //lo necesitamos para pasar un unico puntero al thread
                *socket_cliente_ptr = worker_socket;
    
                pthread_t hilo;
                if (pthread_create(&hilo, NULL, (void *)atender_master_worker, socket_cliente_ptr) != 0) //TODO funcion "atender_master_worker" para interpretar los diferentes mensajes que llegen desde un WORKER
                {
                    log_error(master_logger, "Error al crear hilo");
                    close(worker_socket);
                    free(socket_cliente_ptr);
                    continue;
                }
    
                pthread_detach(hilo);
        }	
        
    }
}


void atender_master_worker(int* socket_ptr) {
    int socket = *socket_ptr;
    free(socket_ptr); 

    op_code cop;
    t_buffer* un_buffer;

    while (1) {
        
        if (recv(socket, &cop, sizeof(op_code), 0) <= 0) {
            log_info(master_logger, "Worker desconectado. Socket: %d", socket);
            break;
        }

        log_info(master_logger, "Código de operación recibido del Worker: %d", cop);

        switch(cop) {
            case HANDSHAKE: {
               
                t_worker* nuevo_worker = malloc(sizeof(t_worker));

                un_buffer = recv_buffer(socket);
                if (!un_buffer) {
                    log_error(master_logger, "Error al recibir buffer HANDSHAKE del Worker");
                    free(nuevo_worker);
                    break;
                }

                int identificador = extraer_int_buffer(un_buffer);

                nuevo_worker->id = identificador;       //creamos el worker
                nuevo_worker->socket_fd = socket;


                log_info(master_logger, "Handshake recibido de Worker: %d con socket %d", identificador, socket);

                free(un_buffer);
                break;
            }

            default:
                log_warning(master_logger, "Mensaje desconocido del Worker. Socket: %d", socket);
                break;
        }
    }


    /*pthread_mutex_lock(&mutex_lista_workers_conectados);
    for (int i = 0; i < list_size(lista_workers_conectados); i++) {
        t_worker* w = list_get(lista_workers_conectados, i);
        if (w->socket_fd == socket) {
            list_remove(lista_workers_conectados, i);
            free(w);
            break;
        }
    }
    pthread_mutex_unlock(&mutex_lista_workers_conectados);*/

    close(socket);
    pthread_exit(NULL);
}


//TODO estas ultimas 2 funciones, pasar  aun archivo de conexiones aparte
