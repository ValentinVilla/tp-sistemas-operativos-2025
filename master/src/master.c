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
