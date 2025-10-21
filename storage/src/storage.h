#ifndef STORAGE_H_
#define STORAGE_H_

#include <stdlib.h>
#include <stdio.h>
#include <stdbool.h>
#include <string.h>
#include <unistd.h>
#include <utils/utils.h>
#include <commons/log.h>
#include <commons/config.h>
#include "fs.h"

// GLOBALES
extern t_log* storage_logger;
extern t_config* storage_config;
extern int socket_servidor;

//ENUMS


// CONFIG
extern char* PUERTO_ESCUCHA;
extern int BLOCK_SIZE;
extern char* PUNTO_MONTAJE;
extern int FS_SIZE;
extern int RETARDO_OPERACION;
extern int RETARDO_ACCESO_BLOQUE;

//ESTRUCTURAS
typedef struct {
    int tamanio;
    char** blocks;
    char estado[32];
} metadata_t;

// FUNCIONES
void iniciar_storage(char* archivo_config);
void iniciar_config(char* ruta);
void esperar_conexiones();
void atender_worker(void* arg);

#endif
