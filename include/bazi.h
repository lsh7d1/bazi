#ifndef BAZI_H
#define BAZI_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BAZI_API __attribute__((visibility("default")))
#define BAZI_ABI_VERSION 1u

typedef struct BaziEngine BaziEngine;
typedef int32_t BaziStatus;
enum {
    BAZI_OK = 0, BAZI_INVALID = -1, BAZI_BAD_PACK = -2,
    BAZI_FOLD = -3, BAZI_GAP = -4, BAZI_UNSPECIFIED = -5,
    BAZI_IO = -6, BAZI_NO_MEMORY = -7, BAZI_RANGE = -8, BAZI_INVALID_PROTOBUF = -9,
    BAZI_INTERNAL = -99
};

enum { BAZI_MAINLAND = 1, BAZI_HONG_KONG = 2, BAZI_MACAU = 3, BAZI_TAIWAN = 4 };
enum { BAZI_AUTO = 0, BAZI_FIXED_UTC8 = 1 };
enum { BAZI_REJECT = 0, BAZI_EARLIER = 1, BAZI_LATER = 2 };
enum { BAZI_CIVIL = 0, BAZI_MEAN_SOLAR = 1, BAZI_APPARENT_SOLAR = 2 };
/* Both modes use the following day's stem for the 23:00 Zi hour. */
enum { BAZI_MIDNIGHT = 0, BAZI_ZI_START = 1 };
enum { BAZI_EXACT = 0, BAZI_WHOLE_MINUTE = 1 };
enum {
    BAZI_DST_WINDOW = 1u, BAZI_DST_APPLIED = 2u, BAZI_FIXED = 4u,
    BAZI_REPEATED = 8u, BAZI_SKIPPED = 16u,
    BAZI_HISTORICAL_APPROX = 32u, BAZI_HISTORICAL_SCALE = 64u,
    BAZI_PREDICTED = 128u, BAZI_NEAR_TERM = 256u,
    BAZI_CROSSES_TERM = 512u, BAZI_NEAR_DAY = 1024u, BAZI_NEAR_HOUR = 2048u
};

typedef struct { int32_t year, month, day; } BaziDate;
typedef struct { int32_t year, month, day, leap; } BaziLunar;
typedef struct { int32_t year, month, day, hour, minute, second, microsecond; } BaziCivil;
/* Zero-based: Jia=0 ... Gui=9, Zi=0 ... Hai=11. */
typedef struct { int32_t stem, branch; } BaziPillar;

typedef struct {
    uint32_t struct_size;
    int32_t region, policy, fold, clock, rollover, precision;
    uint32_t has_longitude;
    double longitude_deg;  /* east positive, required for either solar clock */
    BaziCivil civil;
    uint32_t reserved;
} BaziRequestV1;

/* Candidates in chronological order. Only a successful lookup selects one.
   For a gap, offset_sec holds the actual before/after offsets. */
typedef struct {
    int64_t unix_sec[2], transition_sec;
    int32_t offset_sec[2], is_dst[2], count, selected;
    uint32_t flags, reserved;
} BaziTime;

typedef struct {
    uint32_t struct_size, flags;
    BaziTime time;
    int64_t unix_us, tt_us;
} BaziInstantV1;

typedef struct {
    uint32_t struct_size, flags;
    double longitude_sec, eot_sec;
    BaziCivil mean, apparent;
} BaziSolarV1;

/* TT microseconds relative to 2000-01-01 12:00 TT. Unix microseconds are
   UTC/POSIX, with historical and predicted conversions indicated by flags.
   Term index: 0=Xiaohan, 1=Dahan, 2=Lichun, ... 23=Dongzhi. -1=new moon. */
typedef struct {
    int64_t tt_us, unix_us;
    int32_t term;
    uint32_t flags;
} BaziEvent;

typedef struct {
    uint32_t struct_size, flags;
    BaziInstantV1 instant;
    BaziSolarV1 solar; /* struct_size == 0 if longitude omitted */
    BaziCivil chart_clock;
    BaziLunar lunar; /* fixed UTC+8 calendar date at the birth instant */
    BaziPillar year, month, day, hour;
    BaziEvent previous_jie, next_jie; /* [previous_jie, next_jie) */
    int64_t since_jie_us, until_jie_us;
} BaziChartV1;

typedef struct {
    uint32_t struct_size, astronomy_model;
    char tzdb[16];
    int32_t first_term_year, last_term_year;
    uint32_t moon_count, eot_count;
    int64_t eot_start_tt_us, eot_step_us;
    int64_t confirmed_until_unix_sec; /* exclusive */
} BaziInfoV1;

/* bazi.v1 Protobuf APIs. Non-null request bytes are borrowed for the call
   (maximum 64 KiB). BAZI_OK returns one owned response, including business
   errors. On any ABI error *out is NULL. Buffers outlive their engine. */
typedef struct BaziBuffer BaziBuffer;
BAZI_API BaziStatus bazi_engine_info_v1(const BaziEngine *engine, BaziBuffer **out);
BAZI_API BaziStatus bazi_compute_chart_v1(const BaziEngine *engine,
    const uint8_t *request, size_t size, BaziBuffer **out);
BAZI_API BaziStatus bazi_expand_luck_v1(const BaziEngine *engine,
    const uint8_t *request, size_t size, BaziBuffer **out);
/* Borrowed until destroy. NULL buffer yields NULL and size 0. */
BAZI_API const uint8_t *bazi_buffer_data(const BaziBuffer *buffer, size_t *size);
BAZI_API void bazi_buffer_destroy(BaziBuffer *buffer);

/* V1 records with struct_size must be zero-initialized with struct_size set
   to the caller's size. All output storage belongs to the caller. */
BAZI_API uint32_t bazi_abi_version(void);
/* Paths are NUL-terminated. Input paths and buffers are borrowed only for the call. */
BAZI_API BaziStatus bazi_create_v1(const char *tz_path, const char *astro_path, BaziEngine **out);
BAZI_API BaziStatus bazi_create_from_memory_v1(const uint8_t *tz, size_t tz_size,
    const uint8_t *astro, size_t astro_size, BaziEngine **out);
/* All queries allow concurrent readers. Destroy after all readers finish. */
BAZI_API void bazi_destroy(BaziEngine *engine);
BAZI_API BaziStatus bazi_info_v1(const BaziEngine *engine, BaziInfoV1 *out);
BAZI_API BaziStatus bazi_resolve_v1(const BaziEngine *engine, const BaziRequestV1 *request,
    BaziInstantV1 *out);
BAZI_API BaziStatus bazi_solar_v1(const BaziEngine *engine, int64_t unix_us,
    double longitude_deg, BaziSolarV1 *out);
BAZI_API BaziStatus bazi_term_v1(const BaziEngine *engine, int32_t year, int32_t term, BaziEvent *out);
/* Last conjunction at or before tt_us and the immediately following one. */
BAZI_API BaziStatus bazi_moons_v1(const BaziEngine *engine, int64_t tt_us,
    BaziEvent *previous, BaziEvent *next);
BAZI_API BaziStatus bazi_lunar_from_day_v1(const BaziEngine *engine, int32_t year,
    int32_t month, int32_t day, BaziLunar *out);
BAZI_API BaziStatus bazi_day_from_lunar_v1(const BaziEngine *engine,
    const BaziLunar *date, BaziDate *out);
BAZI_API BaziStatus bazi_compute_v1(const BaziEngine *engine, const BaziRequestV1 *request,
    BaziChartV1 *out);

#ifdef __cplusplus
}
#endif
#endif
