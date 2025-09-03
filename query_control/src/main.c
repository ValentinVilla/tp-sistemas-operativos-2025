#include <utils/utils.h>

int main(int argc, char* argv[]) {
    t_log* qc_logger = log_create("qc.log","QC", 1, LOG_LEVEL_INFO);
    int socket_qc = crear_conexion(qc_logger, "QC", "127.0.0.1", "9001");
    log_info(qc_logger, "Todo cheto");

    while(1){

    };
    return 0;
}
