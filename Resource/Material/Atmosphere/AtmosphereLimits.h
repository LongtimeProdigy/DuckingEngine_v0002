#ifndef DK_ATMOSPHERE_LIMITS_H
#define DK_ATMOSPHERE_LIMITS_H

#define DK_ATMOSPHERE_ABSORPTION_LAYER_COUNT 2u
// The bounce volume packs its X/Z grid into the texture's horizontal dimension.
#define SURFACE_BOUNCE_GRID 16u
// Match the bounce shader's sample budget and minimum cell size used by its integration.
#define SURFACE_BOUNCE_MAX_SAMPLES 64u
#define SURFACE_BOUNCE_MIN_CELL_WORLD_SIZE 0.01f
// Preserve the transmittance shader's existing diagnostic range on the CPU as well.
#define ATMOSPHERE_LUT_MAX_RADIAL_DEPTH 32000.0f

// Keep sampling modes in the same order as the renderer's quality selector.
#define ATMOSPHERE_PRODUCTION 0u
#define ATMOSPHERE_REFERENCE 1u
#define ATMOSPHERE_LIMIT_DEBUG 2u
#define ATMOSPHERE_WORK_DEBUG 3u
#define ATMOSPHERE_TRANSMITTANCE_DEBUG 4u
#define ATMOSPHERE_PREVIEW 5u
// Preview uses a fixed per-pixel budget with enough range to inspect long paths.
#define ATMOSPHERE_PREVIEW_MIN_VIEW_INTERVALS 4u
#define ATMOSPHERE_PREVIEW_MAX_VIEW_INTERVALS 32u

// Shared texture resolutions keep CPU allocation and shader sampling in agreement.
#define ATMOSPHERE_LUT_WIDTH 512u
#define ATMOSPHERE_LUT_HEIGHT 128u
// 다중 산란 LUT의 할당·dispatch·샘플 좌표가 같은 해상도를 사용해야 한다.
#define ATMOSPHERE_MULTIPLESCATTERING_WIDTH 32u
#define ATMOSPHERE_MULTIPLESCATTERING_HEIGHT 32u
#define SKY_WIDTH 64u
#define SKY_HEIGHT 32u
// GGX 거칠기 단계 뒤에 확산 irradiance 한 단계를 배치하는 atlas 형식이다.
#define SKY_SPECULAR_BAND_COUNT 5u
#define SKY_DIFFUSE_BAND SKY_SPECULAR_BAND_COUNT
#define SKY_BANDS (SKY_SPECULAR_BAND_COUNT + 1u)

// 구름 텍스처 해상도는 초기화 비용과 보간 품질을 함께 고려한 값이다.
#define DK_CLOUD_NOISE_SIZE 64
#define DK_CLOUD_WEATHER_SIZE 256

#define DK_CLOUD_LOW_FREQUENCY_CELL_COUNT 4u
#define DK_CLOUD_MID_FREQUENCY_CELL_COUNT 8u
#define DK_CLOUD_HIGH_FREQUENCY_CELL_COUNT 16u

// 샘플의 범위가 넓어 개별 노이즈 셀을 구분하기 어려울 때 사용하는 평균값이다.
#define DK_CLOUD_PERLIN_MEAN 0.5f
#define DK_CLOUD_WORLEY_MEAN 0.48f

#endif
