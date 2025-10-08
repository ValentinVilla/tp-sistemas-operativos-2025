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

// GLOBALES
extern t_log* storage_logger;
extern t_config* storage_config;
extern int socket_servidor;

// CONFIG
extern char* PUERTO_ESCUCHA;
extern int BLOCK_SIZE;
extern char* PUNTO_MONTAJE;
extern int FS_SIZE;

// FUNCIONES
void iniciar_storage(char* archivo_config);
void iniciar_config(char* ruta);
void esperar_conexiones();

#endif
