#ifndef TYPE_H
#define TYPE_H

#include <stdbool.h>

typedef enum
{
    TYPE_VOID,
    TYPE_INT,
    TYPE_FLOAT,
    TYPE_STRING,
    TYPE_CHAR,
    TYPE_BOOL
} VarType;

typedef enum
{
    TYPE_PRIMITIVE,
    TYPE_ARRAY,
    TYPE_STRUCT
} TypeKind;

typedef struct
{
    char *name;
    struct Type *type;
} StructField;

typedef struct Type
{
    TypeKind kind;
    union
    {
        VarType primitive;
        struct
        {
            struct Type *element;
            int size;
        } array;
        struct
        {
            char *name;
            StructField *fields;
            int field_count;
            int field_capacity;
        } struct_def;
    } as;
} Type;

Type *type_primitive(VarType prim);
Type *type_array(Type *element, int size);
Type *type_struct(const char *name);
Type *type_struct_get_field(Type *struct_type, const char *field_name);
void type_struct_add_field(Type *struct_type, const char *name, Type *field_type);
Type *type_struct(const char *name);

bool type_is_primitive(Type *t, VarType prim);
bool type_equal(Type *a, Type *b);
const char *type_to_string(Type *t);
const char *type_to_c_string(Type *t);

#endif