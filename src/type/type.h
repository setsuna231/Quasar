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
    TYPE_STRUCT,
    TYPE_ENUM,
    TYPE_POINTER,
    TYPE_NULL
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
        struct
        {
            char *name;
            char **variants;
            int *values;
            int variant_count;
            int variant_capacity;
        } enum_def;
        struct
        {
            struct Type *element;
        } pointer;
    } as;
} Type;

Type *type_primitive(VarType prim);
Type *type_array(Type *element, int size);
Type *type_struct(const char *name);
Type *type_struct_get_field(Type *struct_type, const char *field_name);
void type_struct_add_field(Type *struct_type, const char *name, Type *field_type);
Type *type_struct(const char *name);
Type *type_enum(const char *name);
void type_enum_add_variant(Type *enum_type, const char *variant_name, int value);
int type_enum_get_value(Type *enum_type, const char *variant_name);
Type *type_pointer(Type *element);
Type *type_null(void);

bool type_is_primitive(Type *t, VarType prim);
bool type_equal(Type *a, Type *b);
const char *type_to_string(Type *t);
const char *type_to_c_string(Type *t);

#endif