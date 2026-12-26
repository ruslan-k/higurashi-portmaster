#include "script.h"

namespace higu {

namespace {

enum class TokKind {
    Eof,
    Ident,
    Int,
    Str,
    LParen, RParen,
    LBrace, RBrace,
    LBracket, RBracket,
    Comma, Semi, Dot, Colon,
    Plus, Minus, Star, Slash, Percent,
    Bang, Amp, Pipe, Caret, Tilde,
    Eq, EqEq, BangEq, Lt, LtEq, Gt, GtEq,
    AmpAmp, PipePipe, PlusPlus, MinusMinus, PlusEq, MinusEq
};

struct Token {
    TokKind kind = TokKind::Eof;
    std::string text;
    int int_val = 0;
    int line = 1;
};

std::vector<Token> tokenize(const std::string& src, std::string& err) {
    std::vector<Token> out;
    size_t i = 0;
    int line = 1;
    const size_t n = src.size();

    while (i < n) {
        char c = src[i];
        if (c == '\r') { i++; continue; }
        if (c == '\n') { line++; i++; continue; }
        if (std::isspace((unsigned char)c)) { i++; continue; }

        // Preprocessor lines (#include, #define, etc.)
        if (c == '#') {
            while (i < n && src[i] != '\n') i++;
            continue;
        }

        // Comments
        if (c == '/' && i + 1 < n && src[i + 1] == '/') {
            i += 2;
            while (i < n && src[i] != '\n') i++;
            continue;
        }
        if (c == '/' && i + 1 < n && src[i + 1] == '*') {
            i += 2;
            while (i + 1 < n && !(src[i] == '*' && src[i + 1] == '/')) {
                if (src[i] == '\n') line++;
                i++;
            }
            if (i + 1 < n) i += 2;
            continue;
        }

        // String literal
        if (c == '"') {
            int st_line = line;
            i++;
            std::string s;
            while (i < n && src[i] != '"') {
                if (src[i] == '\\' && i + 1 < n) {
                    i++;
                    char esc = src[i++];
                    switch (esc) {
                        case 'n': s.push_back('\n'); break;
                        case 'r': s.push_back('\r'); break;
                        case 't': s.push_back('\t'); break;
                        case '"': s.push_back('"'); break;
                        case '\\': s.push_back('\\'); break;
                        default: s.push_back('\\'); s.push_back(esc); break;
                    }
                } else {
                    if (src[i] == '\n') line++;
                    s.push_back(src[i++]);
                }
            }
            if (i < n && src[i] == '"') i++;
            out.push_back(Token{TokKind::Str, std::move(s), 0, st_line});
            continue;
        }

        // Numbers (decimal or 0x hex)
        if (std::isdigit((unsigned char)c)) {
            int st_line = line;
            size_t st = i;
            int val = 0;
            if (c == '0' && i + 1 < n && (src[i + 1] == 'x' || src[i + 1] == 'X')) {
                i += 2;
                while (i < n && std::isxdigit((unsigned char)src[i])) i++;
                val = (int)std::strtol(src.substr(st, i - st).c_str(), nullptr, 16);
            } else {
                while (i < n && std::isdigit((unsigned char)src[i])) i++;
                // Allow float suffix or decimal (rare in Buriko) - truncate or skip .ddd
                if (i < n && src[i] == '.' && i + 1 < n && std::isdigit((unsigned char)src[i + 1])) {
                    i++;
                    while (i < n && std::isdigit((unsigned char)src[i])) i++;
                    if (i < n && (src[i] == 'f' || src[i] == 'F')) i++;
                }
                val = (int)std::strtol(src.substr(st, i - st).c_str(), nullptr, 10);
            }
            out.push_back(Token{TokKind::Int, src.substr(st, i - st), val, st_line});
            continue;
        }

        // Identifiers (allow leading _ or letter or non-ASCII UTF-8)
        if (std::isalpha((unsigned char)c) || c == '_' || (unsigned char)c >= 0x80) {
            int st_line = line;
            size_t st = i;
            while (i < n && (std::isalnum((unsigned char)src[i]) || src[i] == '_' || (unsigned char)src[i] >= 0x80)) {
                i++;
            }
            out.push_back(Token{TokKind::Ident, src.substr(st, i - st), 0, st_line});
            continue;
        }

        // Two-char operators
        char c2 = (i + 1 < n) ? src[i + 1] : 0;
        auto push2 = [&](TokKind k, const char* txt) {
            out.push_back(Token{k, txt, 0, line});
            i += 2;
        };
        if (c == '=' && c2 == '=') { push2(TokKind::EqEq, "=="); continue; }
        if (c == '!' && c2 == '=') { push2(TokKind::BangEq, "!="); continue; }
        if (c == '<' && c2 == '=') { push2(TokKind::LtEq, "<="); continue; }
        if (c == '>' && c2 == '=') { push2(TokKind::GtEq, ">="); continue; }
        if (c == '&' && c2 == '&') { push2(TokKind::AmpAmp, "&&"); continue; }
        if (c == '|' && c2 == '|') { push2(TokKind::PipePipe, "||"); continue; }
        if (c == '+' && c2 == '+') { push2(TokKind::PlusPlus, "++"); continue; }
        if (c == '-' && c2 == '-') { push2(TokKind::MinusMinus, "--"); continue; }
        if (c == '+' && c2 == '=') { push2(TokKind::PlusEq, "+="); continue; }
        if (c == '-' && c2 == '=') { push2(TokKind::MinusEq, "-="); continue; }

        // Single-char tokens
        TokKind sk = TokKind::Eof;
        switch (c) {
            case '(': sk = TokKind::LParen; break;
            case ')': sk = TokKind::RParen; break;
            case '{': sk = TokKind::LBrace; break;
            case '}': sk = TokKind::RBrace; break;
            case '[': sk = TokKind::LBracket; break;
            case ']': sk = TokKind::RBracket; break;
            case ',': sk = TokKind::Comma; break;
            case ';': sk = TokKind::Semi; break;
            case '.': sk = TokKind::Dot; break;
            case ':': sk = TokKind::Colon; break;
            case '+': sk = TokKind::Plus; break;
            case '-': sk = TokKind::Minus; break;
            case '*': sk = TokKind::Star; break;
            case '/': sk = TokKind::Slash; break;
            case '%': sk = TokKind::Percent; break;
            case '!': sk = TokKind::Bang; break;
            case '&': sk = TokKind::Amp; break;
            case '|': sk = TokKind::Pipe; break;
            case '^': sk = TokKind::Caret; break;
            case '~': sk = TokKind::Tilde; break;
            case '=': sk = TokKind::Eq; break;
            case '<': sk = TokKind::Lt; break;
            case '>': sk = TokKind::Gt; break;
            default:
                err = "Unexpected character '" + std::string(1, c) + "' at line " + std::to_string(line);
                return {};
        }
        out.push_back(Token{sk, std::string(1, c), 0, line});
        i++;
    }
    out.push_back(Token{TokKind::Eof, "", 0, line});
    return out;
}

class Parser {
public:
    Parser(const std::vector<Token>& toks) : toks_(toks) {}

    bool parse_file(ParsedScript& out) {
        while (!at_eof()) {
            // Skip stray semicolons or preprocessor directives
            if (match(TokKind::Semi)) continue;

            // Expect: void/var Name() { ... }
            if (check_ident("void") || check_ident("var") || check_ident("int") || check_ident("string")) {
                advance(); // return type
                if (!check(TokKind::Ident)) {
                    error("Expected function name");
                    return false;
                }
                Token name_tok = advance();
                if (!expect(TokKind::LParen, "Expected '(' after function name")) return false;
                // Skip optional params
                while (!at_eof() && !check(TokKind::RParen)) advance();
                if (!expect(TokKind::RParen, "Expected ')' after function params")) return false;
                if (!expect(TokKind::LBrace, "Expected '{' for function body")) return false;

                ScriptFunction fn;
                fn.name = name_tok.text;
                fn.line = name_tok.line;
                while (!at_eof() && !check(TokKind::RBrace)) {
                    auto st = parse_stmt();
                    if (!error_.empty()) return false;
                    if (st) fn.body.push_back(std::move(st));
                }
                if (!expect(TokKind::RBrace, "Expected '}' at end of function")) return false;

                out.function_order.push_back(fn.name);
                out.functions[fn.name] = std::move(fn);
            } else {
                error("Expected function definition, got '" + peek().text + "'");
                return false;
            }
        }
        return true;
    }

    const std::string& error_msg() const { return error_; }

private:
    const std::vector<Token>& toks_;
    size_t pos_ = 0;
    std::string error_;

    const Token& peek(size_t offset = 0) const {
        size_t idx = pos_ + offset;
        return idx < toks_.size() ? toks_[idx] : toks_.back();
    }
    bool at_eof() const { return peek().kind == TokKind::Eof; }
    bool check(TokKind k) const { return peek().kind == k; }
    bool check_ident(const char* s) const { return peek().kind == TokKind::Ident && peek().text == s; }
    Token advance() { Token t = peek(); if (!at_eof()) pos_++; return t; }
    bool match(TokKind k) { if (check(k)) { advance(); return true; } return false; }

    void error(const std::string& msg) {
        if (error_.empty()) {
            error_ = "Line " + std::to_string(peek().line) + ": " + msg;
        }
    }

    bool expect(TokKind k, const char* msg) {
        if (check(k)) { advance(); return true; }
        error(std::string(msg) + " (got '" + peek().text + "')");
        return false;
    }

    bool is_type_keyword(const Token& t) const {
        return t.kind == TokKind::Ident && (
            t.text == "int" || t.text == "string" || t.text == "char" ||
            t.text == "bool" || t.text == "float" ||
            t.text == "ST_Vector" || t.text == "ST_MtnCtrlElement"
        );
    }

    std::unique_ptr<Stmt> parse_stmt() {
        if (match(TokKind::Semi)) return nullptr;
        int ln = peek().line;

        if (check(TokKind::LBrace)) {
            advance();
            auto blk = std::make_unique<Stmt>();
            blk->kind = Stmt::Block;
            blk->line = ln;
            while (!at_eof() && !check(TokKind::RBrace)) {
                auto s = parse_stmt();
                if (!error_.empty()) return nullptr;
                if (s) blk->stmts.push_back(std::move(s));
            }
            expect(TokKind::RBrace, "Expected '}'");
            return blk;
        }

        if (check_ident("if")) {
            advance();
            expect(TokKind::LParen, "Expected '(' after if");
            auto cond = parse_expr();
            expect(TokKind::RParen, "Expected ')' after if condition");
            auto then_b = parse_stmt();
            std::unique_ptr<Stmt> else_b;
            if (check_ident("else")) {
                advance();
                else_b = parse_stmt();
            }
            auto st = std::make_unique<Stmt>();
            st->kind = Stmt::If;
            st->line = ln;
            st->expr = std::move(cond);
            st->then_branch = std::move(then_b);
            st->else_branch = std::move(else_b);
            return st;
        }

        if (check_ident("while")) {
            advance();
            expect(TokKind::LParen, "Expected '(' after while");
            auto cond = parse_expr();
            expect(TokKind::RParen, "Expected ')' after while condition");
            auto body = parse_stmt();
            auto st = std::make_unique<Stmt>();
            st->kind = Stmt::While;
            st->line = ln;
            st->expr = std::move(cond);
            st->then_branch = std::move(body);
            return st;
        }

        if (check_ident("for")) {
            advance();
            expect(TokKind::LParen, "Expected '(' after for");
            auto st = std::make_unique<Stmt>();
            st->kind = Stmt::For;
            st->line = ln;
            if (!check(TokKind::Semi)) {
                st->init_stmt = parse_stmt();
            } else {
                advance();
            }
            if (!check(TokKind::Semi)) {
                st->expr = parse_expr();
            }
            expect(TokKind::Semi, "Expected ';' after for condition");
            if (!check(TokKind::RParen)) {
                st->post_expr = parse_expr();
            }
            expect(TokKind::RParen, "Expected ')' after for clauses");
            st->then_branch = parse_stmt();
            return st;
        }

        if (check_ident("return")) {
            advance();
            auto st = std::make_unique<Stmt>();
            st->kind = Stmt::Return;
            st->line = ln;
            if (!check(TokKind::Semi)) st->expr = parse_expr();
            match(TokKind::Semi);
            return st;
        }

        if (check_ident("break")) {
            advance();
            match(TokKind::Semi);
            auto st = std::make_unique<Stmt>();
            st->kind = Stmt::Break;
            st->line = ln;
            return st;
        }

        // Variable declaration: int x = 5; or char Item[2]; or string a, b;
        if (is_type_keyword(peek()) && peek(1).kind == TokKind::Ident) {
            std::string ty = advance().text;
            auto blk = std::make_unique<Stmt>();
            blk->kind = Stmt::Block;
            blk->line = ln;
            while (true) {
                Token vn = advance();
                auto vd = std::make_unique<Stmt>();
                vd->kind = Stmt::VarDecl;
                vd->line = ln;
                vd->var_type = ty;
                vd->var_name = vn.text;
                if (match(TokKind::LBracket)) {
                    if (check(TokKind::Int)) {
                        vd->array_size = advance().int_val;
                    } else {
                        vd->array_size = 16;
                        if (!check(TokKind::RBracket)) parse_expr();
                    }
                    expect(TokKind::RBracket, "Expected ']' in array decl");
                }
                if (match(TokKind::Eq)) {
                    vd->expr = parse_expr();
                }
                blk->stmts.push_back(std::move(vd));
                if (!match(TokKind::Comma)) break;
            }
            expect(TokKind::Semi, "Expected ';' after variable declaration");
            if (blk->stmts.size() == 1) return std::move(blk->stmts[0]);
            return blk;
        }

        // Expression statement (allow ':' typo as in Ep10 flow.txt Wait(500): or stray ident typo as in Ep09 test.txt)
        auto e = parse_expr();
        if (!error_.empty()) return nullptr;
        if (check(TokKind::Semi) || check(TokKind::Colon)) {
            advance();
        } else if (e->kind == Expr::Ident) {
            // Stray identifier typo like ";z\n" in dev test.txt — ignore cleanly
            return nullptr;
        } else {
            expect(TokKind::Semi, "Expected ';' after expression");
        }
        auto st = std::make_unique<Stmt>();
        st->kind = Stmt::ExprStmt;
        st->line = ln;
        st->expr = std::move(e);
        return st;
    }

    std::unique_ptr<Expr> parse_expr() { return parse_assign(); }

    std::unique_ptr<Expr> parse_assign() {
        auto left = parse_or();
        if (check(TokKind::Eq) || check(TokKind::PlusEq) || check(TokKind::MinusEq)) {
            Token op = advance();
            auto right = parse_assign();
            auto e = std::make_unique<Expr>();
            e->kind = Expr::Assign;
            e->str_val = op.text;
            e->lhs = std::move(left);
            e->rhs = std::move(right);
            e->line = op.line;
            return e;
        }
        return left;
    }

    std::unique_ptr<Expr> parse_or() {
        auto left = parse_and();
        while (check(TokKind::PipePipe)) {
            Token op = advance();
            auto right = parse_and();
            auto e = std::make_unique<Expr>();
            e->kind = Expr::Binary; e->str_val = "||"; e->lhs = std::move(left); e->rhs = std::move(right); e->line = op.line;
            left = std::move(e);
        }
        return left;
    }

    std::unique_ptr<Expr> parse_and() {
        auto left = parse_bitor();
        while (check(TokKind::AmpAmp)) {
            Token op = advance();
            auto right = parse_bitor();
            auto e = std::make_unique<Expr>();
            e->kind = Expr::Binary; e->str_val = "&&"; e->lhs = std::move(left); e->rhs = std::move(right); e->line = op.line;
            left = std::move(e);
        }
        return left;
    }

    std::unique_ptr<Expr> parse_bitor() {
        auto left = parse_bitand();
        while (check(TokKind::Pipe) || check(TokKind::Caret)) {
            Token op = advance();
            auto right = parse_bitand();
            auto e = std::make_unique<Expr>();
            e->kind = Expr::Binary; e->str_val = op.text; e->lhs = std::move(left); e->rhs = std::move(right); e->line = op.line;
            left = std::move(e);
        }
        return left;
    }

    std::unique_ptr<Expr> parse_bitand() {
        auto left = parse_eq();
        while (check(TokKind::Amp)) {
            Token op = advance();
            auto right = parse_eq();
            auto e = std::make_unique<Expr>();
            e->kind = Expr::Binary; e->str_val = "&"; e->lhs = std::move(left); e->rhs = std::move(right); e->line = op.line;
            left = std::move(e);
        }
        return left;
    }

    std::unique_ptr<Expr> parse_eq() {
        auto left = parse_rel();
        while (check(TokKind::EqEq) || check(TokKind::BangEq)) {
            Token op = advance();
            auto right = parse_rel();
            auto e = std::make_unique<Expr>();
            e->kind = Expr::Binary; e->str_val = op.text; e->lhs = std::move(left); e->rhs = std::move(right); e->line = op.line;
            left = std::move(e);
        }
        return left;
    }

    std::unique_ptr<Expr> parse_rel() {
        auto left = parse_add();
        while (check(TokKind::Lt) || check(TokKind::LtEq) || check(TokKind::Gt) || check(TokKind::GtEq)) {
            Token op = advance();
            auto right = parse_add();
            auto e = std::make_unique<Expr>();
            e->kind = Expr::Binary; e->str_val = op.text; e->lhs = std::move(left); e->rhs = std::move(right); e->line = op.line;
            left = std::move(e);
        }
        return left;
    }

    std::unique_ptr<Expr> parse_add() {
        auto left = parse_mul();
        while (check(TokKind::Plus) || check(TokKind::Minus)) {
            Token op = advance();
            auto right = parse_mul();
            auto e = std::make_unique<Expr>();
            e->kind = Expr::Binary; e->str_val = op.text; e->lhs = std::move(left); e->rhs = std::move(right); e->line = op.line;
            left = std::move(e);
        }
        return left;
    }

    std::unique_ptr<Expr> parse_mul() {
        auto left = parse_unary();
        while (check(TokKind::Star) || check(TokKind::Slash) || check(TokKind::Percent)) {
            Token op = advance();
            auto right = parse_unary();
            auto e = std::make_unique<Expr>();
            e->kind = Expr::Binary; e->str_val = op.text; e->lhs = std::move(left); e->rhs = std::move(right); e->line = op.line;
            left = std::move(e);
        }
        return left;
    }

    std::unique_ptr<Expr> parse_unary() {
        if (check(TokKind::Minus) || check(TokKind::Plus) || check(TokKind::Bang) || check(TokKind::Tilde)) {
            Token op = advance();
            auto e = std::make_unique<Expr>();
            e->kind = Expr::Unary;
            e->str_val = op.text;
            e->lhs = parse_unary();
            e->line = op.line;
            return e;
        }
        return parse_postfix();
    }

    std::unique_ptr<Expr> parse_postfix() {
        auto e = parse_primary();
        while (true) {
            if (match(TokKind::LBracket)) {
                auto idx = parse_expr();
                expect(TokKind::RBracket, "Expected ']'");
                auto node = std::make_unique<Expr>();
                node->kind = Expr::Index;
                node->lhs = std::move(e);
                node->rhs = std::move(idx);
                node->line = peek().line;
                e = std::move(node);
            } else if (match(TokKind::Dot)) {
                Token mem = advance();
                auto node = std::make_unique<Expr>();
                node->kind = Expr::Member;
                node->lhs = std::move(e);
                node->str_val = mem.text;
                node->line = mem.line;
                e = std::move(node);
            } else if (check(TokKind::PlusPlus) || check(TokKind::MinusMinus)) {
                Token op = advance();
                auto node = std::make_unique<Expr>();
                node->kind = Expr::Unary;
                node->str_val = "post" + op.text;
                node->lhs = std::move(e);
                node->line = op.line;
                e = std::move(node);
            } else {
                break;
            }
        }
        return e;
    }

    std::unique_ptr<Expr> parse_primary() {
        Token t = peek();
        if (t.kind == TokKind::Int) {
            advance();
            auto e = std::make_unique<Expr>();
            e->kind = Expr::IntLit;
            e->int_val = t.int_val;
            e->line = t.line;
            return e;
        }
        if (t.kind == TokKind::Str) {
            advance();
            std::string val = t.text;
            // Support adjacent C string literal concatenation ("foo" "bar")
            while (check(TokKind::Str)) {
                val += advance().text;
            }
            auto e = std::make_unique<Expr>();
            e->kind = Expr::StrLit;
            e->str_val = std::move(val);
            e->line = t.line;
            return e;
        }
        if (t.kind == TokKind::LParen) {
            advance();
            auto inner = parse_expr();
            expect(TokKind::RParen, "Expected ')'");
            return inner;
        }
        if (t.kind == TokKind::Ident) {
            advance();
            if (match(TokKind::LParen)) {
                auto call = std::make_unique<Expr>();
                call->kind = Expr::Call;
                call->str_val = t.text;
                call->line = t.line;
                if (!check(TokKind::RParen)) {
                    while (!check(TokKind::RParen) && !at_eof()) {
                        call->args.push_back(parse_expr());
                        if (!match(TokKind::Comma)) break;
                    }
                }
                expect(TokKind::RParen, "Expected ')' after call arguments");
                return call;
            }
            auto id = std::make_unique<Expr>();
            id->kind = Expr::Ident;
            id->str_val = t.text;
            id->line = t.line;
            return id;
        }
        error("Unexpected token '" + t.text + "' in expression");
        return std::make_unique<Expr>();
    }
};

void linearize_stmt(const Stmt* s, std::vector<ExecOp>& ops, std::vector<int>* break_targets) {
    if (!s) return;
    switch (s->kind) {
        case Stmt::Block:
            for (const auto& child : s->stmts) {
                linearize_stmt(child.get(), ops, break_targets);
            }
            break;
        case Stmt::ExprStmt:
        case Stmt::VarDecl:
            ops.push_back(ExecOp{ExecOp::EvalStmt, s, s->expr.get(), -1, s->line});
            break;
        case Stmt::Return:
            ops.push_back(ExecOp{ExecOp::ReturnOp, s, s->expr.get(), -1, s->line});
            break;
        case Stmt::Break:
            if (break_targets) {
                int idx = (int)ops.size();
                ops.push_back(ExecOp{ExecOp::Jump, s, nullptr, -1, s->line});
                break_targets->push_back(idx);
            }
            break;
        case Stmt::If: {
            int jf_idx = (int)ops.size();
            ops.push_back(ExecOp{ExecOp::JumpIfFalse, s, s->expr.get(), -1, s->line});
            linearize_stmt(s->then_branch.get(), ops, break_targets);
            if (s->else_branch) {
                int jmp_end = (int)ops.size();
                ops.push_back(ExecOp{ExecOp::Jump, s, nullptr, -1, s->line});
                ops[jf_idx].target = (int)ops.size();
                linearize_stmt(s->else_branch.get(), ops, break_targets);
                ops[jmp_end].target = (int)ops.size();
            } else {
                ops[jf_idx].target = (int)ops.size();
            }
            break;
        }
        case Stmt::While: {
            std::vector<int> local_breaks;
            int loop_start = (int)ops.size();
            int jf_idx = (int)ops.size();
            ops.push_back(ExecOp{ExecOp::JumpIfFalse, s, s->expr.get(), -1, s->line});
            linearize_stmt(s->then_branch.get(), ops, &local_breaks);
            ops.push_back(ExecOp{ExecOp::Jump, s, nullptr, loop_start, s->line});
            int end_pc = (int)ops.size();
            ops[jf_idx].target = end_pc;
            for (int b : local_breaks) ops[b].target = end_pc;
            break;
        }
        case Stmt::For: {
            std::vector<int> local_breaks;
            if (s->init_stmt) linearize_stmt(s->init_stmt.get(), ops, break_targets);
            int loop_start = (int)ops.size();
            int jf_idx = -1;
            if (s->expr) {
                jf_idx = (int)ops.size();
                ops.push_back(ExecOp{ExecOp::JumpIfFalse, s, s->expr.get(), -1, s->line});
            }
            linearize_stmt(s->then_branch.get(), ops, &local_breaks);
            if (s->post_expr) {
                ops.push_back(ExecOp{ExecOp::EvalStmt, nullptr, s->post_expr.get(), -1, s->line});
            }
            ops.push_back(ExecOp{ExecOp::Jump, s, nullptr, loop_start, s->line});
            int end_pc = (int)ops.size();
            if (jf_idx >= 0) ops[jf_idx].target = end_pc;
            for (int b : local_breaks) ops[b].target = end_pc;
            break;
        }
    }
}

} // namespace

bool parse_buriko_script(const std::string& name, const std::string& source, ParsedScript& out) {
    out = ParsedScript{};
    out.name = name;
    std::string lex_err;
    auto toks = tokenize(source, lex_err);
    if (!lex_err.empty()) {
        out.error = lex_err;
        return false;
    }
    Parser p(toks);
    if (!p.parse_file(out)) {
        out.error = p.error_msg();
        return false;
    }
    return true;
}

bool compile_buriko_script(const std::string& name, const std::string& source, CompiledScript& out) {
    out = CompiledScript{};
    if (!parse_buriko_script(name, source, out.parsed)) return false;
    for (const auto& [fn_name, fn] : out.parsed.functions) {
        CompiledFunc cf;
        cf.name = fn_name;
        for (const auto& st : fn.body) {
            linearize_stmt(st.get(), cf.ops, nullptr);
        }
        cf.ops.push_back(ExecOp{ExecOp::ReturnOp, nullptr, nullptr, -1, fn.line});
        out.funcs[fn_name] = std::move(cf);
    }
    return true;
}

} // namespace higu
