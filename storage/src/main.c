#include "storage.h"

int main(int argc, char* argv[]) {
    if (argc < 2) {
        printf("Uso: %s [archivo_config]\n", argv[0]);
        return EXIT_FAILURE;
    }

    iniciar_storage(argv[1]);
    esperar_conexiones();
    
    return 0;
}
