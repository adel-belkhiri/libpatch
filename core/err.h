/*
 * SPDX-License-Identifier: LGPL-2.1-only
 *
 * Copyright (c) 2022 Olivier Dion <olivier.dion@polymtl.ca>
 */

#ifndef PATCH_UTILS_ERR_H
#define PATCH_UTILS_ERR_H

extern void init_err(void);
extern void fini_err(void);

extern void err_pushi(const char *str, size_t len);
#define err_pushi(STR)					\
	err_pushi(STR,					\
		  __builtin_choose_expr(		\
			  __builtin_constant_p(STR),	\
			  sizeof(STR) -1,		\
			  strlen(STR)))

extern void err_pushf(const char *fmt, ...);

#define err_push(FMT, ...)				\
	__builtin_choose_expr(				\
		MLL_AND(MLL_TRUE __VA_OPT__(, MLL_TRUE)	\
			,MLL_FALSE),			\
		err_pushf(FMT, ##__VA_ARGS__),		\
		err_pushi(FMT))

extern void err_reset(void);
extern const char *flush_err(const char *errstr);
extern const char *err_map_str(patch_err err);

extern int last_err;

#endif
