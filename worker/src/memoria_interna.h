#ifndef MEMORIA_INTERNA_H_
#define MEMORIA_INTERNA_H_

#include <stdint.h>
#include <stdbool.h>
#include <commons/collections/list.h>
#include <pthread.h>
#include "gestor_worker.h"   

#include <commons/string.h>
#include <unistd.h> // usleep
#include <sys/time.h>   //Usada para el gettimeofday en : static uint64_t timestamp_now()

// Estructura para cada página cargada en memoria
typedef struct {
    char* file_tag;         // Ejemplo: "MATERIAS:BASE"
    int pagina;             // número de página lógica dentro del File:Tag
    int marco;              // número de marco físico en memoria interna
    bool modificado;        
    bool uso;               // bit de uso (para CLOCK-M)
    uint64_t timestamp;     // último acceso (para LRU)
} entrada_pagina_t;

// GLOBALES de memoria
extern void* memoria_interna;
extern int cant_marcos;
extern t_list* tabla_paginas;   // lista de entrada_pagina_t*

// Inicialización
void memoria_inicializar();
void memoria_destruir();

// Acceso
void memoria_escribir(uint32_t query_id, const char* file_tag, int direccion, const char* valor);
char* memoria_leer(uint32_t query_id, const char* file_tag, int direccion, int tamanio);

// Mantenimiento
void flush_file(const char* file_tag, uint32_t query_id);
void flush_todas_las_paginas(uint32_t query_id);  // Flush de TODAS las páginas modificadas
void liberar_paginas_file(const char* file_tag, uint32_t query_id);

#endif