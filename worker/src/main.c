#include <utils/utils.h>

int main(int argc, char* argv[]) {
    char *archivo_config = argv[1];
    int identificador = atoi(argv[2]);

    t_log *worker_logger = log_create("worker.log", "Worker", 1, LOG_LEVEL_INFO);
    int socket_worker = crear_conexion(worker_logger, "Worker", "127.0.0.1", "9001");
    log_info(worker_logger, "Todo cheto el worker");


    t_buffer* un_buffer = crear_buffer();

    add_string_to_buffer(un_buffer, archivo_config);
    add_int_to_buffer(un_buffer, identificador);
    t_paquete* un_paquete = crear_paquete(HANDSHAKE_WORKER, un_buffer);
    enviar_paquete(un_paquete, socket_worker);

    while (1)
    {
    };
    return 0;

}
