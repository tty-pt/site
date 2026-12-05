#ifndef AUTH_DICT_H
#define AUTH_DICT_H

#include "../i18n/i18n_dict.h"

static const i18n_entry_t auth_dict[] = {
	{ "Account confirmed", "Conta confirmada" },
	{ "Account confirmed. You can now log in.", "Conta confirmada. Já pode iniciar sessão." },
	{ "Already have an account?", "Já tem uma conta?" },
	{ "Check your email", "Verifique o seu email" },
	{ "Check your email to confirm your account.", "Verifique o seu email para confirmar a sua conta." },
	{ "Confirm account", "Confirmar conta" },
	{ "Confirm password", "Confirmar palavra-passe" },
	{ "Confirm password:", "Confirmar palavra-passe:" },
	{ "Could not send confirmation email", "Não foi possível enviar o email de confirmação" },
	{ "Don't have an account?", "Não tem uma conta?" },
	{ "Email:", "Email:" },
	{ "Invalid confirmation", "Confirmação inválida" },
	{ "Invalid credentials", "Credenciais inválidas" },
	{ "Log in", "Entrar" },
	{ "Log in here", "Inicie sessão aqui" },
	{ "Password", "Palavra-passe" },
	{ "Password:", "Palavra-passe:" },
	{ "Passwords do not match", "As palavras-passe não coincidem" },
	{ "Register", "Registar" },
	{ "Register here", "Registe-se aqui" },
	{ "Sign in", "Iniciar sessão" },
	{ "Username", "Nome de utilizador" },
	{ "Username already exists", "Nome de utilizador já existe" },
	{ "Username:", "Nome de utilizador:" },
	{ "Valid email address is required", "É necessário um endereço de email válido" },
	{ "SSH Keys", "Chaves SSH" },
	{ "Access Tokens", "Tokens de Acesso" },
	{ "Label:", "Etiqueta:" },
	{ "Public SSH key:", "Chave pública SSH:" },
	{ "Add SSH key", "Adicionar chave SSH" },
	{ "Registered keys", "Chaves registadas" },
	{ "No SSH keys registered yet.", "Ainda não existem chaves SSH registadas." },
	{ "Remove", "Remover" },
	{ "Revoke", "Revogar" },
	{ "active", "ativo" },
	{ "revoked", "revogado" },
	{ "Copy this token now — it will not be shown again:", "Copie este token agora — não voltará a ser mostrado:" },
	{ "Git read (clone/fetch)", "Leitura Git (clone/fetch)" },
	{ "Git write (push)", "Escrita Git (push)" },
	{ "Create token", "Criar token" },
	{ "Active & revoked tokens", "Tokens ativos e revogados" },
	{ "No access tokens created yet.", "Ainda não existem tokens de acesso criados." }
};

#define AUTH_DICT_COUNT (sizeof(auth_dict) / sizeof(auth_dict[0]))

#endif /* AUTH_DICT_H */
