#include "type/type.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

static Type prim_int = {.kind = TYPE_PRIMITIVE, .as.primitive = TYPE_INT};
static Type prim_float = {.kind = TYPE_PRIMITIVE, .as.primitive = TYPE_FLOAT};
static Type prim_string = {.kind = TYPE_PRIMITIVE, .as.primitive = TYPE_STRING};
static Type prim_char = {.kind = TYPE_PRIMITIVE, .as.primitive = TYPE_CHAR};
static Type prim_bool = {.kind = TYPE_PRIMITIVE, .as.primitive = TYPE_BOOL};
static Type prim_void = {.kind = TYPE_PRIMITIVE, .as.primitive = TYPE_VOID};
static Type null_type = {.kind = TYPE_NULL};

Type *type_primitive(VarType prim)
{
    switch (prim)
    {
    case TYPE_INT:
        return &prim_int;
    case TYPE_FLOAT:
        return &prim_float;
    case TYPE_STRING:
        return &prim_string;
    case TYPE_CHAR:
        return &prim_char;
    case TYPE_BOOL:
        return &prim_bool;
    case TYPE_VOID:
        return &prim_void;
    default:
        return NULL;
    }
}

Type *type_array(Type *element, int size)
{
    Type *t = malloc(sizeof(Type));
    if (!t)
        return NULL;
    t->kind = TYPE_ARRAY;
    t->as.array.element = element;
    t->as.array.size = size;
    return t;
}

bool type_is_primitive(Type *t, VarType prim)
{
    return t && t->kind == TYPE_PRIMITIVE && t->as.primitive == prim;
}

bool type_equal(Type *a, Type *b)
{
    if (!a || !b)
        return false;
    if (a->kind != b->kind)
        return false;
    if (a->kind == TYPE_PRIMITIVE)
        return a->as.primitive == b->as.primitive;
    if (a->kind == TYPE_ARRAY)
    {
        return a->as.array.size == b->as.array.size &&
               type_equal(a->as.array.element, b->as.array.element);
    }
    if (a->kind == TYPE_STRUCT)
    {
        return strcmp(a->as.struct_def.name, b->as.struct_def.name) == 0;
    }
    if (a->kind == TYPE_ENUM)
    {
        return strcmp(a->as.enum_def.name, b->as.enum_def.name) == 0;
    }
    if (a->kind == TYPE_POINTER)
    {
        return type_equal(a->as.pointer.element, b->as.pointer.element);
    }
    if (a->kind == TYPE_NULL)
    {
        return b->kind == TYPE_NULL;
    }
    return false;
}

const char *type_to_string(Type *t)
{
    static char bufs[8][64];
    static int idx = 0;
    if (!t)
        return "unknown";
    if (t->kind == TYPE_PRIMITIVE)
    {
        switch (t->as.primitive)
        {
        case TYPE_INT:
            return "int";
        case TYPE_FLOAT:
            return "float";
        case TYPE_STRING:
            return "string";
        case TYPE_CHAR:
            return "char";
        case TYPE_BOOL:
            return "bool";
        case TYPE_VOID:
            return "void";
        default:
            return "unknown";
        }
    }
    if (t->kind == TYPE_ARRAY)
    {
        idx = (idx + 1) % 8;
        const char *inner = type_to_string(t->as.array.element);
        snprintf(bufs[idx], 64, "%s[%d]", inner, t->as.array.size);
        return bufs[idx];
    }
    if (t->kind == TYPE_POINTER)
    {
        idx = (idx + 1) % 8;
        const char *inner = type_to_string(t->as.pointer.element);
        snprintf(bufs[idx], 64, "%s*", inner);
        return bufs[idx];
    }
    if (t->kind == TYPE_STRUCT)
        return t->as.struct_def.name;
    if (t->kind == TYPE_ENUM)
        return t->as.enum_def.name;
    if (t->kind == TYPE_NULL)
        return "null";
    return "unknown";
}

const char *type_to_c_string(Type *t)
{
    static char bufs[8][64];
    static int idx = 0;
    if (!t)
        return "void*";
    if (t->kind == TYPE_PRIMITIVE)
    {
        switch (t->as.primitive)
        {
        case TYPE_INT:
            return "int";
        case TYPE_FLOAT:
            return "double";
        case TYPE_STRING:
            return "char *";
        case TYPE_CHAR:
            return "char";
        case TYPE_BOOL:
            return "bool";
        case TYPE_VOID:
            return "void";
        default:
            return "void*";
        }
    }
    if (t->kind == TYPE_ARRAY)
        return type_to_c_string(t->as.array.element);
    if (t->kind == TYPE_POINTER)
    {
        idx = (idx + 1) % 8;
        const char *inner = type_to_c_string(t->as.pointer.element);
        snprintf(bufs[idx], 64, "%s*", inner);
        return bufs[idx];
    }
    if (t->kind == TYPE_STRUCT)
        return t->as.struct_def.name;
    if (t->kind == TYPE_ENUM)
        return t->as.enum_def.name;
    if (t->kind == TYPE_NULL)
        return "void*";
    return "void*";
}
Type *type_struct(const char *name)
{
    Type *t = malloc(sizeof(Type));
    t->kind = TYPE_STRUCT;
    t->as.struct_def.name = strdup(name);
    t->as.struct_def.field_capacity = 4;
    t->as.struct_def.field_count = 0;
    t->as.struct_def.fields = malloc(sizeof(StructField) * t->as.struct_def.field_capacity);
    return t;
}

void type_struct_add_field(Type *struct_type, const char *name, Type *field_type)
{
    if (struct_type->as.struct_def.field_count >= struct_type->as.struct_def.field_capacity)
    {
        struct_type->as.struct_def.field_capacity *= 2;
        struct_type->as.struct_def.fields = realloc(struct_type->as.struct_def.fields,
                                                    sizeof(StructField) * struct_type->as.struct_def.field_capacity);
    }
    int i = struct_type->as.struct_def.field_count++;
    struct_type->as.struct_def.fields[i].name = strdup(name);
    struct_type->as.struct_def.fields[i].type = field_type;
}

Type *type_struct_get_field(Type *struct_type, const char *field_name)
{
    for (int i = 0; i < struct_type->as.struct_def.field_count; i++)
    {
        if (strcmp(struct_type->as.struct_def.fields[i].name, field_name) == 0)
        {
            return struct_type->as.struct_def.fields[i].type;
        }
    }
    return NULL;
}

Type *type_enum(const char *name)
{
    Type *t = malloc(sizeof(Type));
    t->kind = TYPE_ENUM;
    t->as.enum_def.name = strdup(name);
    t->as.enum_def.variant_capacity = 4;
    t->as.enum_def.variant_count = 0;
    t->as.enum_def.variants = malloc(sizeof(char *) * t->as.enum_def.variant_capacity);
    t->as.enum_def.values = malloc(sizeof(int) * t->as.enum_def.variant_capacity);
    return t;
}

void type_enum_add_variant(Type *enum_type, const char *variant_name, int value)
{
    if (enum_type->as.enum_def.variant_count >= enum_type->as.enum_def.variant_capacity)
    {
        enum_type->as.enum_def.variant_capacity *= 2;
        enum_type->as.enum_def.variants = realloc(enum_type->as.enum_def.variants, sizeof(char *) * enum_type->as.enum_def.variant_capacity);
        enum_type->as.enum_def.values = realloc(enum_type->as.enum_def.values, sizeof(int) * enum_type->as.enum_def.variant_capacity);
    }
    int i = enum_type->as.enum_def.variant_count++;
    enum_type->as.enum_def.variants[i] = strdup(variant_name);
    enum_type->as.enum_def.values[i] = value;
}

int type_enum_get_value(Type *enum_type, const char *variant_name)
{
    for (int i = 0; i < enum_type->as.enum_def.variant_count; i++)
    {
        if (strcmp(enum_type->as.enum_def.variants[i], variant_name) == 0)
        {
            return enum_type->as.enum_def.values[i];
        }
    }
    return -1; /* Not found */
}

Type *type_null(void)
{
    return &null_type;
}

Type *type_pointer(Type *element)
{
    Type *t = malloc(sizeof(Type));
    if (!t)
        return NULL;
    t->kind = TYPE_POINTER;
    t->as.pointer.element = element;
    return t;
}