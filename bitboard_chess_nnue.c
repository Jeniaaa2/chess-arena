#include <omp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { WP, WN, WB, WR, WQ, WK, BP, BN, BB, BR, BQ, BK };
static uint64_t kn_att[64], kg_att[64], pw_att[2][64], zob_pc[12][64], zob_side, zob_castle[16], zob_ep[65];
static const uint64_t FA = 0x0101010101010101ULL, FH = 0x8080808080808080ULL;
static const uint64_t FAB = 0x0303030303030303ULL, FGH = 0xC0C0C0C0C0C0C0C0ULL;

typedef struct { uint64_t bb[12], occ[3], key; int side, castle, ep; } Pos;
typedef struct { uint64_t key; int16_t score; uint8_t depth, flag; uint32_t best; } TTEntry;
#define TT_SIZE (1 << 20)
static TTEntry tt[TT_SIZE];

#define MV(f,t,p,pr,fl) ((uint32_t)((f)|((t)<<6)|((p)<<12)|((pr)<<16)|((fl)<<20)))
static const int PVAL[12] = {100, 320, 330, 500, 900, 20000, -100, -320, -330, -500, -900, -20000};
static const int PST_CENTER[64] = {
    -15,-10,-10,-10,-10,-10,-10,-15,  -5,  5,  5,  5,  5,  5,  5, -5,
     -5, 10, 15, 20, 20, 15, 10, -5,  -5, 10, 22, 30, 30, 22, 10, -5,
     -5, 10, 22, 30, 30, 22, 10, -5,  -5, 10, 15, 20, 20, 15, 10, -5,
     -5,  5,  5,  5,  5,  5,  5, -5, -15,-10,-10,-10,-10,-10,-10,-15
};

static uint64_t xorshift64(uint64_t *s) { uint64_t x = *s; x ^= x << 13; x ^= x >> 7; x ^= x << 17; return *s = x; }

static void init_all(void) {
    uint64_t seed = 0x9E3779B97F4A7C15ULL;
    for (int p = 0; p < 12; p++) for (int s = 0; s < 64; s++) zob_pc[p][s] = xorshift64(&seed);
    zob_side = xorshift64(&seed);
    for (int i = 0; i < 16; i++) zob_castle[i] = xorshift64(&seed);
    for (int i = 0; i <= 64; i++) zob_ep[i] = xorshift64(&seed);
    for (int s = 0; s < 64; s++) {
        uint64_t b = 1ULL << s;
        kn_att[s] = ((b&~FA)<<15)|((b&~FH)<<17)|((b&~FAB)<<6)|((b&~FGH)<<10)|((b&~FH)>>15)|((b&~FA)>>17)|((b&~FGH)>>6)|((b&~FAB)>>10);
        kg_att[s] = ((b&~FA)<<7)|(b<<8)|((b&~FH)<<9)|((b&~FA)>>1)|((b&~FH)<<1)|((b&~FA)>>9)|(b>>8)|((b&~FH)>>7);
        pw_att[0][s] = ((b&~FA)<<7)|((b&~FH)<<9);
        pw_att[1][s] = ((b&~FH)>>7)|((b&~FA)>>9);
    }
}

static uint64_t calc_key(const Pos *p) {
    uint64_t k = zob_castle[p->castle] ^ zob_ep[p->ep + 1] ^ (p->side ? zob_side : 0);
    for (int pc = 0; pc < 12; pc++) { uint64_t b = p->bb[pc]; while (b) { int s = __builtin_ctzll(b); b &= b-1; k ^= zob_pc[pc][s]; } }
    return k;
}

static inline uint64_t r_att(int s, uint64_t o) {
    uint64_t a = 0; int r = s>>3, f = s&7;
    for (int rr=r+1; rr<8; rr++) { uint64_t b=1ULL<<(rr*8+f); a|=b; if(o&b) break; }
    for (int rr=r-1; rr>=0; rr--) { uint64_t b=1ULL<<(rr*8+f); a|=b; if(o&b) break; }
    for (int ff=f+1; ff<8; ff++) { uint64_t b=1ULL<<(r*8+ff); a|=b; if(o&b) break; }
    for (int ff=f-1; ff>=0; ff--) { uint64_t b=1ULL<<(r*8+ff); a|=b; if(o&b) break; }
    return a;
}

static inline uint64_t b_att(int s, uint64_t o) {
    uint64_t a = 0; int r = s>>3, f = s&7;
    for (int rr=r+1,ff=f+1; rr<8&&ff<8; rr++,ff++) { uint64_t b=1ULL<<(rr*8+ff); a|=b; if(o&b) break; }
    for (int rr=r+1,ff=f-1; rr<8&&ff>=0; rr++,ff--) { uint64_t b=1ULL<<(rr*8+ff); a|=b; if(o&b) break; }
    for (int rr=r-1,ff=f+1; rr>=0&&ff<8; rr--,ff++) { uint64_t b=1ULL<<(rr*8+ff); a|=b; if(o&b) break; }
    for (int rr=r-1,ff=f-1; rr>=0&&ff>=0; rr--,ff--) { uint64_t b=1ULL<<(rr*8+ff); a|=b; if(o&b) break; }
    return a;
}

static inline int attacked(const Pos *p, int s, int by) {
    int o = by * 6;
    if ((pw_att[by^1][s] & p->bb[o]) || (kn_att[s] & p->bb[o+1]) || (kg_att[s] & p->bb[o+5])) return 1;
    if ((r_att(s, p->occ[2]) & (p->bb[o+3]|p->bb[o+4])) || (b_att(s, p->occ[2]) & (p->bb[o+2]|p->bb[o+4]))) return 1;
    return 0;
}

static int gen(const Pos *p, uint32_t *m, int caps_only) {
    int n = 0, us = p->side, th = us^1, o = us*6;
    uint64_t own = p->occ[us], opp = p->occ[th], all = p->occ[2], pw = p->bb[o];
    while (pw) {
        int f = __builtin_ctzll(pw); pw &= pw-1; int r = f>>3;
        if (!us) {
            if (!caps_only && !(all & (1ULL<<(f+8)))) {
                if (r==6) for(int pr=1;pr<=4;pr++) m[n++]=MV(f,f+8,0,pr,0);
                else { m[n++]=MV(f,f+8,0,0,0); if(r==1 && !(all&(1ULL<<(f+16)))) m[n++]=MV(f,f+16,0,0,4); }
            }
            uint64_t c = pw_att[0][f] & opp;
            while(c){ int t=__builtin_ctzll(c); c&=c-1; if(r==6) for(int pr=1;pr<=4;pr++) m[n++]=MV(f,t,0,pr,0); else m[n++]=MV(f,t,0,0,0); }
            if (p->ep!=-1 && (pw_att[0][f]&(1ULL<<p->ep))) m[n++]=MV(f,p->ep,0,0,1);
        } else {
            if (!caps_only && !(all & (1ULL<<(f-8)))) {
                if (r==1) for(int pr=7;pr<=10;pr++) m[n++]=MV(f,f-8,6,pr,0);
                else { m[n++]=MV(f,f-8,6,0,0); if(r==6 && !(all&(1ULL<<(f-16)))) m[n++]=MV(f,f-16,6,0,4); }
            }
            uint64_t c = pw_att[1][f] & opp;
            while(c){ int t=__builtin_ctzll(c); c&=c-1; if(r==1) for(int pr=7;pr<=10;pr++) m[n++]=MV(f,t,6,pr,0); else m[n++]=MV(f,t,6,0,0); }
            if (p->ep!=-1 && (pw_att[1][f]&(1ULL<<p->ep))) m[n++]=MV(f,p->ep,6,0,1);
        }
    }
    for (int pt=1; pt<=5; pt++) {
        uint64_t b = p->bb[o+pt];
        while(b) {
            int f = __builtin_ctzll(b); b &= b-1;
            uint64_t a = (pt==1)?kn_att[f]:(pt==2)?b_att(f,all):(pt==3)?r_att(f,all):(pt==4)?(b_att(f,all)|r_att(f,all)):kg_att[f];
            a &= caps_only ? opp : ~own;
            while(a){ int t=__builtin_ctzll(a); a&=a-1; m[n++]=MV(f,t,o+pt,0,0); }
        }
    }
    if (!caps_only) {
        if (!us) {
            if ((p->castle&1) && !(all&0x60ULL) && !attacked(p,4,1) && !attacked(p,5,1) && !attacked(p,6,1)) m[n++]=MV(4,6,5,0,2);
            if ((p->castle&2) && !(all&0x0EULL) && !attacked(p,4,1) && !attacked(p,3,1) && !attacked(p,2,1)) m[n++]=MV(4,2,5,0,2);
        } else {
            if ((p->castle&4) && !(all&0x6000000000000000ULL) && !attacked(p,60,0) && !attacked(p,61,0) && !attacked(p,62,0)) m[n++]=MV(60,62,11,0,2);
            if ((p->castle&8) && !(all&0x0E00000000000000ULL) && !attacked(p,60,0) && !attacked(p,59,0) && !attacked(p,58,0)) m[n++]=MV(60,58,11,0,2);
        }
    }
    return n;
}
static int step(Pos *p, uint32_t m) {
    int f=m&63, t=(m>>6)&63, pc=(m>>12)&15, pr=(m>>16)&15, fl=(m>>20)&15, us=p->side, th=us^1;
    uint64_t fb=1ULL<<f, tb=1ULL<<t;
    if (fl==1) p->bb[th*6] &= ~(1ULL<<(us?t+8:t-8));
    else if (p->occ[th]&tb) for(int i=th*6;i<th*6+6;i++) if(p->bb[i]&tb){ p->bb[i]&=~tb; break; }
    p->bb[pc] &= ~fb; p->bb[pr?pr:pc] |= tb;
    if (fl==2) { if(t==6) p->bb[3]^=0xA0ULL; else if(t==2) p->bb[3]^=0x9ULL; else if(t==62) p->bb[9]^=0xA000000000000000ULL; else p->bb[9]^=0x900000000000000ULL; }
    static const int cm[64]={13,15,15,15,12,15,15,14,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,7,15,15,15,3,15,15,11};
    p->castle &= cm[f] & cm[t]; p->ep = (fl==4) ? (us?f-8:f+8) : -1;
    p->occ[0]=p->bb[0]|p->bb[1]|p->bb[2]|p->bb[3]|p->bb[4]|p->bb[5];
    p->occ[1]=p->bb[6]|p->bb[7]|p->bb[8]|p->bb[9]|p->bb[10]|p->bb[11];
    p->occ[2]=p->occ[0]|p->occ[1]; p->side=th;
    if (attacked(p, __builtin_ctzll(p->bb[us*6+5]), th)) return 0;
    p->key = calc_key(p); return 1;
}


static int16_t nnue_w1[768][64], nnue_b1[64], nnue_w2[64];
static int32_t nnue_b2 = 0;
static int nnue_loaded = 0;

static void load_nnue(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return;
    uint32_t in_d = 0, hid_d = 0;
    if (fread(&in_d, 4, 1, f) == 1 && fread(&hid_d, 4, 1, f) == 1 && in_d == 768 && hid_d == 64) {
        if (fread(nnue_w1, sizeof(int16_t), 768 * 64, f) == 768 * 64 &&
            fread(nnue_b1, sizeof(int16_t), 64, f) == 64 &&
            fread(nnue_w2, sizeof(int16_t), 64, f) == 64 &&
            fread(&nnue_b2, sizeof(int32_t), 1, f) == 1) {
            nnue_loaded = 1;
        }
    }
    fclose(f);
}

static int eval_nnue(const Pos *p) {
    if (!nnue_loaded) return 0;
    int32_t acc[64];
    for (int h = 0; h < 64; h++) acc[h] = nnue_b1[h];
    for (int pc = 0; pc < 12; pc++) {
        uint64_t b = p->bb[pc];
        while (b) {
            int s = __builtin_ctzll(b); b &= b - 1;
            const int16_t *w = nnue_w1[pc * 64 + s];
            for (int h = 0; h < 64; h++) acc[h] += w[h];
        }
    }
    int32_t out = nnue_b2;
    for (int h = 0; h < 64; h++) {
        int32_t v = acc[h] < 0 ? 0 : (acc[h] > 512 ? 512 : acc[h]); // Clipped ReLU
        out += v * nnue_w2[h];
    }
    int cp = out >> 8;
    return p->side ? -cp : cp;
}

static int eval(const Pos *p) {
    int sc = 0, phase = __builtin_popcountll(p->occ[2]);
    for (int pc = 0; pc < 12; pc++) {
        uint64_t b = p->bb[pc]; int sign = (pc < 6) ? 1 : -1, pt = pc % 6;
        while (b) {
            int s = __builtin_ctzll(b); b &= b-1;
            int r = (pc < 6) ? (s >> 3) : (7 - (s >> 3));
            sc += PVAL[pc];
            if (pt == 0) sc += sign * (r * (phase < 12 ? 18 : 8) + (PST_CENTER[s] >> 1));
            else if (pt == 1 || pt == 2) sc += sign * PST_CENTER[s];
            else if (pt == 5) sc += sign * (phase < 12 ? PST_CENTER[s] : -(r * 12));
        }
    }
    int base_sc = p->side ? -sc : sc;
    return nnue_loaded ? ((base_sc * 3 + eval_nnue(p)) >> 2) : base_sc;
}

static uint64_t nodes_searched = 0, stop_ms = 0;
static int aborted = 0;
#pragma omp threadprivate(tt, nodes_searched, stop_ms, aborted)
static uint64_t now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec*1000ULL + t.tv_nsec/1000000ULL; }

static int qsearch(const Pos *p, int alpha, int beta) {
    if ((++nodes_searched & 4095) == 0 && stop_ms && now_ms() >= stop_ms) { aborted = 1; return 0; }
    int stand = eval(p);
    if (stand >= beta) return beta;
    if (stand > alpha) alpha = stand;
    uint32_t m[128]; int n = gen(p, m, 1);
    for (int i = 0; i < n; i++) {
        Pos np = *p; if (!step(&np, m[i])) continue;
        int sc = -qsearch(&np, -beta, -alpha);
        if (aborted) return 0;
        if (sc >= beta) return beta;
        if (sc > alpha) alpha = sc;
    }
    return alpha;
}

static int search(const Pos *p, int depth, int alpha, int beta, int ply, int allow_null) {
    if ((++nodes_searched & 4095) == 0 && stop_ms && now_ms() >= stop_ms) { aborted = 1; return 0; }
    int in_chk = attacked(p, __builtin_ctzll(p->bb[p->side*6+5]), p->side^1);
    if (in_chk) depth++;
    if (depth <= 0) return qsearch(p, alpha, beta);
    TTEntry *te = &tt[p->key & (TT_SIZE - 1)];
    uint32_t tt_move = 0;
    if (te->key == p->key) {
        tt_move = te->best;
        if (te->depth >= depth && ply > 0) {
            if (te->flag == 1) return te->score;
            if (te->flag == 2 && te->score <= alpha) return alpha;
            if (te->flag == 3 && te->score >= beta) return beta;
        }
    }
    if (allow_null && !in_chk && depth >= 3 && __builtin_popcountll(p->occ[p->side]) > 3) {
        Pos np = *p; np.side ^= 1; np.ep = -1; np.key ^= zob_side ^ zob_ep[p->ep+1] ^ zob_ep[0];
        int sc = -search(&np, depth - 3 - (depth > 6), -beta, -beta + 1, ply + 1, 0);
        if (aborted) return 0;
        if (sc >= beta) return beta;
    }
    uint32_t m[256]; int n = gen(p, m, 0), sc_mv[256];
    for (int i = 0; i < n; i++) {
        int t = (m[i]>>6)&63, pr = (m[i]>>16)&15;
        sc_mv[i] = (m[i] == tt_move) ? 100000 : ((p->occ[p->side^1] & (1ULL<<t)) ? 20000 : 0) + (pr ? 15000 : 0);
    }
    int legal = 0, best = -30000, orig_a = alpha; uint32_t best_m = 0;
    for (int i = 0; i < n; i++) {
        int bi = i; for (int j = i+1; j < n; j++) if (sc_mv[j] > sc_mv[bi]) bi = j;
        uint32_t cm = m[bi]; int cs = sc_mv[bi]; m[bi] = m[i]; sc_mv[bi] = sc_mv[i];
        Pos np = *p; if (!step(&np, cm)) continue;
        legal++;
        int sc;
        if (legal == 1) sc = -search(&np, depth - 1, -beta, -alpha, ply + 1, 1);
        else {
            int red = (depth >= 3 && legal > 3 && cs == 0 && !in_chk) ? 1 : 0;
            sc = -search(&np, depth - 1 - red, -alpha - 1, -alpha, ply + 1, 1);
            if (!aborted && sc > alpha && (red || sc < beta)) sc = -search(&np, depth - 1, -beta, -alpha, ply + 1, 1);
        }
        if (aborted) return 0;
        if (sc > best) { best = sc; best_m = cm; }
        if (sc > alpha) { alpha = sc; if (alpha >= beta) break; }
    }
    if (!legal) return in_chk ? (-29000 + ply) : 0;
    te->key = p->key; te->score = (int16_t)best; te->depth = (uint8_t)depth; te->best = best_m;
    te->flag = (best <= orig_a) ? 2 : (best >= beta ? 3 : 1);
    return best;
}

static void startpos(Pos *p) {
    Pos s = {{0xFF00ULL,0x42ULL,0x24ULL,0x81ULL,0x8ULL,0x10ULL,0xFF000000000000ULL,0x4200000000000000ULL,0x2400000000000000ULL,0x8100000000000000ULL,0x800000000000000ULL,0x1000000000000000ULL},{0xFFFFULL,0xFFFF000000000000ULL,0xFFFF00000000FFFFULL},0,0,15,-1};
    *p = s; p->key = calc_key(p);
}

static void move_str(uint32_t m, char *out) {
    int f = m&63, t = (m>>6)&63, pr = (m>>16)&15;
    out[0] = 'a'+(f&7); out[1] = '1'+(f>>3); out[2] = 'a'+(t&7); out[3] = '1'+(t>>3);
    if (pr) { const char *pc = " nbrq  nbrq"; out[4] = pc[pr]; out[5] = 0; } else out[4] = 0;
}

static void apply_uci_move(Pos *p, const char *s) {
    uint32_t m[256]; int n = gen(p, m, 0); char buf[8];
    for (int i = 0; i < n; i++) { move_str(m[i], buf); if (!strncmp(buf, s, strlen(buf))) { step(p, m[i]); return; } }
}


#ifdef __EMSCRIPTEN__
#include <emscripten.h>
static char wasm_best_buf[16];
EMSCRIPTEN_KEEPALIVE
const char* wasm_bestmove(const char *moves_str, int movetime_ms) {
    static int inited = 0;
    if (!inited) { init_all(); load_nnue("nnue_weights.bin"); inited = 1; }
    Pos p; startpos(&p);
    if (moves_str && moves_str[0]) {
        char buf[4096]; strncpy(buf, moves_str, sizeof(buf) - 1); buf[sizeof(buf) - 1] = 0;
        char *sp, *tok = strtok_r(buf, " \t\r\n", &sp);
        while (tok) { apply_uci_move(&p, tok); tok = strtok_r(NULL, " \t\r\n", &sp); }
    }
    nodes_searched = 0;
    stop_ms = now_ms() + (uint64_t)(movetime_ms > 20 ? movetime_ms : 50);
    aborted = 0;
    uint32_t best = 0;
    for (int d = 1; d <= 12; d++) {
        search(&p, d, -30000, 30000, 0, 1);
        if (aborted && d > 1) break;
        if (tt[p.key & (TT_SIZE - 1)].best) best = tt[p.key & (TT_SIZE - 1)].best;
    }
    move_str(best, wasm_best_buf);
    return wasm_best_buf;
}

static char wasm_moves_buf[4096];
EMSCRIPTEN_KEEPALIVE
const char* wasm_legal_moves(const char *moves_str) {
    static int inited = 0;
    if (!inited) { init_all(); load_nnue("nnue_weights.bin"); inited = 1; }
    Pos p; startpos(&p);
    if (moves_str && moves_str[0]) {
        char buf[4096]; strncpy(buf, moves_str, sizeof(buf) - 1); buf[sizeof(buf) - 1] = 0;
        char *sp, *tok = strtok_r(buf, " \t\r\n", &sp);
        while (tok) { apply_uci_move(&p, tok); tok = strtok_r(NULL, " \t\r\n", &sp); }
    }
    uint32_t m[256]; int n = gen(&p, m, 0), pos = 0;
    wasm_moves_buf[0] = 0;
    for (int i = 0; i < n; i++) {
        Pos np = p;
        if (step(&np, m[i])) {
            char mb[8]; move_str(m[i], mb);
            pos += snprintf(wasm_moves_buf + pos, sizeof(wasm_moves_buf) - pos, "%s%s", pos ? " " : "", mb);
        }
    }
    return wasm_moves_buf;
}

#endif

int main(int argc, char **argv) {
    init_all(); const char *wf = (argc > 1 && strcmp(argv[1], "bench")) ? argv[1] : "nnue_weights.bin"; load_nnue(wf); Pos p; startpos(&p);
    if (argc > 1 && !strcmp(argv[1], "bench")) {
        nodes_searched = 0; stop_ms = now_ms() + 1000; aborted = 0;
        uint32_t best = 0; int max_d = 0, score = 0;
        #pragma omp parallel for schedule(dynamic, 1)
        for (int t_id = 0; t_id < 4; t_id++) { if (t_id > 0) { Pos tp = p; search(&tp, 6 + (t_id & 1), -30000, 30000, 0, 1); } }
        for (int d = 1; d <= 16; d++) {
            int s = search(&p, d, -30000, 30000, 0, 1);
            if (aborted) break;
            score = s; max_d = d; best = tt[p.key & (TT_SIZE - 1)].best;
        }
        char mb[8]; move_str(best, mb);
        printf("♟️ BITBOARD-NNUE-768x64x1-ZOBRIST v3.0 [1с бенчмарк]: глубина=%d полуходов | узлов=%llu | лучший ход=%s (оценка=%+d)\n",
               max_d, (unsigned long long)nodes_searched, mb, score);
        return 0;
    }
    char line[8192];
    while (fgets(line, sizeof(line), stdin)) {
        if (!strncmp(line, "uci", 3)) { printf("id name Bitboard-NNUE-Zobrist-v2\nid author Jeniaaa2\nuciok\n"); fflush(stdout); }
        else if (!strncmp(line, "isready", 7)) { printf("readyok\n"); fflush(stdout); }
        else if (!strncmp(line, "ucinewgame", 10)) { memset(tt, 0, sizeof(tt)); startpos(&p); }
        else if (!strncmp(line, "position", 8)) {
            startpos(&p); char *mv = strstr(line, "moves");
            if (mv) { char *sp, *tok = strtok_r(mv + 5, " \t\r\n", &sp); while (tok) { apply_uci_move(&p, tok); tok = strtok_r(NULL, " \t\r\n", &sp); } }
        } else if (!strncmp(line, "go", 2)) {
            int mt = 200; char *pm = strstr(line, "movetime"); if (pm) mt = atoi(pm + 8);
            nodes_searched = 0; stop_ms = now_ms() + (uint64_t)(mt > 20 ? mt - 10 : 15); aborted = 0;
            uint32_t best = 0;
            // Safe threadprivate OpenMP
            for (int d = 1; d <= 14; d++) {
                search(&p, d, -30000, 30000, 0, 1);
                if (aborted && d > 1) break;
                if (tt[p.key & (TT_SIZE - 1)].best) best = tt[p.key & (TT_SIZE - 1)].best;
            }
            char mb[8]; move_str(best, mb); printf("bestmove %s\n", mb); fflush(stdout);
        } else if (!strncmp(line, "quit", 4)) break;
    }
    return 0;
}
