#pragma once

#include "common.h"

namespace higu {

// Runtime value in Buriko scripts
struct Value {
    enum Type { Null, Int, Str, Ident } type = Null;
    int i = 0;
    std::string s;

    static Value null() { return Value{}; }
    static Value make_int(int v) { Value x; x.type = Int; x.i = v; return x; }
    static Value make_str(std::string v) { Value x; x.type = Str; x.s = std::move(v); return x; }
    static Value make_ident(std::string v) { Value x; x.type = Ident; x.s = std::move(v); return x; }

    int as_int() const {
        if (type == Int) return i;
        if (type == Str) return std::atoi(s.c_str());
        return 0;
    }
    bool as_bool() const { return as_int() != 0; }
    std::string as_str() const {
        if (type == Str || type == Ident) return s;
        if (type == Int) return std::to_string(i);
        return "";
    }
    bool is_null() const { return type == Null; }
};

struct Expr {
    enum Kind {
        IntLit, StrLit, Ident, Unary, Binary, Call, Index, Assign, Member
    } kind = IntLit;
    int int_val = 0;
    std::string str_val; // literal, ident, op, call name, member name
    std::unique_ptr<Expr> lhs;
    std::unique_ptr<Expr> rhs;
    std::vector<std::unique_ptr<Expr>> args;
    int line = 0;
};

struct Stmt {
    enum Kind {
        ExprStmt,
        VarDecl,
        If,
        While,
        For,
        Block,
        Return,
        Break
    } kind = ExprStmt;
    int line = 0;

    // VarDecl: var_type ("int","string","char","ST_Vector"), var_name, array_size (-1 if scalar), init_expr
    std::string var_type;
    std::string var_name;
    int array_size = -1;
    std::unique_ptr<Expr> expr; // ExprStmt, VarDecl init, If/While/For cond, Return val
    std::unique_ptr<Stmt> init_stmt; // For init
    std::unique_ptr<Expr> post_expr; // For post
    std::unique_ptr<Stmt> then_branch;
    std::unique_ptr<Stmt> else_branch;
    std::vector<std::unique_ptr<Stmt>> stmts; // Block
};

struct ScriptFunction {
    std::string name;
    int line = 0;
    std::vector<std::unique_ptr<Stmt>> body;
};

struct ParsedScript {
    std::string name;
    std::unordered_map<std::string, ScriptFunction> functions;
    std::vector<std::string> function_order;
    std::string error;
};

bool parse_buriko_script(const std::string& name, const std::string& source, ParsedScript& out);

// Linearized bytecode-like instruction per statement inside a function so VM can yield/suspend & serialize cleanly!
struct ExecOp {
    enum Kind {
        EvalStmt,     // Evaluate expr or vardecl
        JumpIfFalse,  // Eval expr, if !truthy -> pc = target
        Jump,         // pc = target
        ReturnOp
    } kind = EvalStmt;
    const Stmt* stmt = nullptr;
    const Expr* expr = nullptr;
    int target = -1;
    int line = 0;
};

struct CompiledFunc {
    std::string name;
    std::vector<ExecOp> ops;
};

struct CompiledScript {
    ParsedScript parsed;
    std::unordered_map<std::string, CompiledFunc> funcs;
};

bool compile_buriko_script(const std::string& name, const std::string& source, CompiledScript& out);

} // namespace higu
