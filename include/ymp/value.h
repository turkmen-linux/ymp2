#ifndef _ymp1_value_h
#define _ymp1_value_h

#include <stdbool.h>
#include <string.h>

char *ymp1_get_value(char *name);
void ymp1_set_value(char *name, char *value);
void ymp1_set_value_readonly(char *name, char *value);
bool ymp1_get_bool(char *name);
void ymp1_set_bool(char *name, bool value);
char **ymp1_get_variable_names(int *len);

#define get_value ymp1_get_value
#define set_value ymp1_set_value
#define set_value_readonly ymp1_set_value_readonly
#define get_bool ymp1_get_bool
#define set_bool ymp1_set_bool
#define get_variable_names ymp1_get_variable_names

#endif
