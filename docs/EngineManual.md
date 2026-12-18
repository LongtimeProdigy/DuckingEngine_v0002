# DuckingEngine 사용설명서

**개발 재개 순서**　아래 표에서 작업을 고른다 → 지정된 레벨을 실행한다 → 기준 화면과 GPU 시간을 남긴다 → 한 항목만 바꾼다 → 같은 카메라에서 정지·이동 결과를 비교한다.

목표는 **AAA급 실사 그래픽의 액션 게임**이다. 현재 실행 프로그램은 Windows C++ / DirectX 12 기반의 실시간 장면 뷰어다. 자유 카메라로 자연환경을 탐색하고, XML로 구성한 지형·식생·캐릭터를 렌더링하며, 조명과 효과를 조정할 수 있다. 현재 기본 실행 흐름에는 플레이어 조작, 충돌 판정, 전투 루프가 연결되어 있지 않다. 장면 편집은 파일에서, 실행 중 비교는 Inspector에서 한다.

<a id="index"></a>
## 무엇을 다시 개발할까

| 작업 | 먼저 실행할 장면과 첫 동작 | 처음 열 위치 |
|---|---|---|
| [빌드·입력·시점 복원](#start) | FoliageTest에서 우클릭 드래그 | [Camera.cpp](../Camera.cpp#L124) |
| [새 레벨·나무·목초 배치](#level) | FoliageTest에서 나무 한 그루의 크기 변경 | [SceneManager::loadLevel](../SceneManager.cpp#L436) |
| [지형 생성·스트리밍·LOD](#terrain) | ForestValley에서 X=1024m 경계 왕복 | [prepareTerrainStreaming](../SceneManager.cpp#L768) |
| [절차적 잔디·바람](#grass) | ForestValley의 배치 맵 안에서 지면 접근 | [drawGrass](../SceneRenderer.cpp#L2027) |
| [메시·머티리얼·애니메이션](#model) | FoliageTest 복사본에서 원점 부근 관찰 | [GameModule.cpp](../GameModule.cpp#L14) |
| [대기·구름·그림자·식생 투과광](#sky) | ForestValley에서 Light 탭 열기 | [prepareShaderData](../SceneRenderer.cpp#L879) |
| [바다·후처리](#image) | 원점 부근 수면 또는 F2 발광 관찰 | [updateRender](../SceneRenderer.cpp#L2431) |
| [이펙트·궤적](#effect) | FoliageTest에서 F2~F5 | [renderUI](../SceneRenderer.cpp#L1197) |
| [렌더 패스·셰이더·GPU 자원](#frame) | Debug에서 Reload shaders | [RenderPassGroup.xml](../Resource/RenderPass/RenderPassGroup.xml) |
| [성능·오류·회귀 테스트](#debug) | GPU 탭에서 Reset peaks | [GPU 계측 UI](../SceneRenderer.cpp#L1548) |

2026-12-14 작업 트리 기준. 기존 Debug TerrainCooker로 FoliageTest 1개와 ForestValley 64개 Section의 `--verify-world` 통과를 확인했다. 아래 화면 판정은 직접 실행할 테스트 절차다. 줄 번호가 달라지면 표의 함수명으로 검색한다. 특히 [이펙트](#effect)는 아직 커밋되지 않은 파일에 의존한다.

<a id="start"></a>
## 1. 빌드하고 원하는 장면 열기

Visual Studio 2022의 C++ 데스크톱 워크로드, v143, Windows SDK, DX12 GPU를 준비한다. [DXC 배치 안내](../README.md#빌드-및-forest-valley-실행)에 따라 `lib/dxc_2026_08_11/bin/x64/`에 `dxcompiler.dll`, `dxil.dll`을 둔다. 저장소 루트에서 **Developer PowerShell**을 연다.

```powershell
msbuild .\DuckingEngine_v0002.sln /restore /p:RestorePackagesConfig=true /p:Configuration=Debug /p:Platform=x64
```

**빠른 확인용**　다음 한 줄은 10×10m Grid와 GLB 식생을 고정된 시작 시점에서 연다. 화면에 나무와 목초가 보이고 이동할 수 있으면 입력과 기본 렌더링을 확인한 것이다.

```powershell
.\Platform\x64\Debug\Binaries\DuckginEngine_v0002.exe -r=Resource --level=Scenes/FoliageTest.xml -w=1280 -h=720 -s=Low
```

**통합 확인용**　다음 한 줄은 8.192km 정사각 월드에서 Clipmap, 배치 식생, 절차적 잔디와 대기를 함께 실행한다.

```powershell
.\Platform\x64\Debug\Binaries\DuckginEngine_v0002.exe -r=Resource --level=Scenes/ForestValley.xml -w=1920 -h=1080 -s=High
```

- 실행 파일은 **Duckgin**으로 시작한다. 솔루션명은 **Ducking**이다. 첫 빌드에서는 NuGet으로 Agility SDK를 복원한다.
- VS 디버깅은 x64 Debug를 고르고 프로젝트 속성 → 디버깅에서 작업 디렉터리를 `$(ProjectDir)`로, 명령 인수를 위 실행 줄의 `-r`부터 끝까지로 설정한다. 로컬에 `DuckginEngine_v0002.args.json`이 있으면 다른 PC에서 사용할 때 절대 경로를 수정한다.
- [인수 파서](../main.cpp#L76)는 `--이름=값` 또는 `-약어=값`을 받는다. `--resourcePath/-r` 기준으로 **필수** `--level`을 읽는다. `Resource/Scenes/...`로 다시 시작하면 경로가 중복된다. `--width/-w`, `--height/-h` 기본값은 1920×1080이다.
- `--HardwareSpec/-s`의 Low는 대기 Low, Medium·High·생략은 Production이다. 식생 수나 지형 LOD까지 일괄 변경하는 옵션은 없다. 성능 비교 시 두 장면의 해상도와 품질 인수를 먼저 통일한다.

### 이동과 화면 조작

| 입력 | 동작 |
|---|---|
| W/S, A/D, E/Q | 카메라 기준 전후, 좌우, 위아래. 위아래 이동도 시선 회전의 영향을 받는다. |
| 우클릭 드래그 또는 J/L, I/K | 좌우·상하 회전 |
| Caps Lock 누름, Shift 누름 | 이동량 각각 10배, 30배. 둘을 함께 누르면 곱해진다. |
| F1, Esc | UI 전체 토글, 종료 확인 |
| 상단 Inspector, `...` → Bring inspector back | 설정 창 열기, 화면 밖으로 나간 창 복구 |
| Debug → Position / Rotation | 월드 위치와 회전값(rad) 읽기 |

입력이 멎으면 마우스를 UI 밖으로 옮기고 게임 창에 포커스를 준다. [InputModule](../InputModule.cpp) → [Camera::update](../Camera.cpp#L124)에서 입력 차단과 ImGui 캡처를 검사한다. Xbox 스틱도 읽지만 현재 조기 반환 조건에서 왼쪽 스틱을 두 번 검사하므로 오른쪽 스틱 단독 회전은 이 조건부터 점검한다.

**같은 시점으로 돌아오기**　Debug는 [camera-state.txt 저장·복원](../Camera.cpp#L15)을 사용한다. 파일 위치는 `Resource/editor/data/camera-state.txt`다. [레벨 Camera](../Camera.h#L43)가 있으면 저장된 시점을 덮어 적용하고 해당 실행의 시점 저장을 끈다. FoliageTest는 재실행하면 원래 구도로 돌아온다. ForestValley는 저장된 시점에 따라 궤도에서 시작할 수도 있다. Scene → Surface는 지표 프리셋으로 이동하며 레벨 시작 구도 복원은 재실행으로 한다.

<a id="level"></a>
## 2. 테스트 레벨 만들기와 정적 메시 배치

1. [FoliageTest.xml](../Resource/Scenes/FoliageTest.xml)을 같은 폴더의 `MyTest.xml`로 복사한다. 위 실행 명령에서 `--level=Scenes/MyTest.xml`만 바꾼다.
2. `Camera`의 X/Y/Z는 위치, TargetX/Y/Z는 **바라볼 월드 지점**이다. 두 점은 달라야 한다. 예를 들어 위치 (604.3, 4.25, 592.2)에서 (605, 3.4, 605)를 본다. Debug에 표시된 회전값을 Target에 넣지 않는다.
3. `Terrain`은 필수다. World는 지형 manifest, ModelProperty는 표면 재질이다. OriginX/Z는 월드 평면 이동량이다. Geometry는 Grid 또는 Clipmap이며 생략하면 Clipmap이다. 작은 테스트 지형의 32셀 × 0.3125m가 X/Z 600~610m에 놓인다.
4. `StaticMeshPlacements`를 하나씩 빼고 재실행해 [Pasture](../Resource/Scenes/FoliageTest/Pasture.xml)와 [Vegetation](../Resource/Scenes/FoliageTest/Vegetation.xml)의 기여를 분리한다. 개별 수정은 배치 XML도 복사하고 MyTest의 Path를 복사본으로 바꾼 뒤 진행한다.
5. Vegetation 복사본의 첫 TreeSmall02 인스턴스에서 Scale을 1.679에서 0.8로 바꿔 재실행한다. 해당 나무만 작아져야 한다. 복사본에서 값을 복원한다.

[loadStaticMeshPlacements](../SceneObjectManager.cpp#L86)는 Model의 Path와 하나 이상의 Instance를 읽는다. 각 Instance는 X/Y/Z(m), Yaw(rad), 양수인 균일 Scale이 필요하다. **Y는 파일에 기록된 절대 높이**다. 지형을 옮기거나 높이를 바꾸면 배치도 갱신한다. 모델별 인스턴스 버퍼 → [drawSceneGeometry의 청크 가시성 검사](../SceneRenderer.cpp#L1855) → 보이는 범위의 인스턴스 드로우 순서다. 회전할 때 나무가 통째로 사라지면 청크 경계와 `_staticMeshVisibleChunkCount`를 살핀다.

<a id="terrain"></a>
## 3. 지형 데이터 생성과 스트리밍

**기존 지형부터 검증**　TerrainCooker는 별도 프로젝트다. 루트에서 실행하고 각 검증 직후 `$LASTEXITCODE`가 0인지 확인한다.

```powershell
msbuild .\tools\TerrainCooker\TerrainCooker.vcxproj /p:Configuration=Debug /p:Platform=x64
$cooker = '.\tools\TerrainCooker\x64\Debug\TerrainCooker.exe'
& $cooker --verify-world Resource/Scenes/FoliageTest/Terrain/terrain.xml
& $cooker --verify-world Resource/Scenes/PracticeTerrain/Cooked/Sections_2048/terrain.xml
```

**새 높이맵 사용**　[Cooker 인수와 파일 규격](../Tools/TerrainCooker/README.md)을 따라 Gray8/16 → 단일 .dkterrain → `--verify` → `--split` → `--verify-world` 순으로 진행한다. 예를 들어 직접 준비한 16385² Gray16 이미지라면 아래처럼 별도 폴더에 생성한다. 위에서 지정한 `$cooker`를 사용한다.

```powershell
& $cooker Platform/MyHeight.png Platform/MyWorld.dkterrain 0.5 -16 768 128 3
& $cooker --verify Platform/MyWorld.dkterrain
& $cooker --split Platform/MyWorld.dkterrain Resource/Scenes/MyWorld 2048
& $cooker --verify-world Resource/Scenes/MyWorld/terrain.xml
```

[ForestValley.xml](../Resource/Scenes/ForestValley.xml) 복사본의 World를 `Scenes/MyWorld/terrain.xml`로 바꾸고 Grass와 기존 배치 참조를 먼저 뺀다. 새 manifest의 최소 샘플과 원점을 확인해 카메라를 배치한다. 표면을 확인한 뒤 식생을 맞춘다.

| 증상 | 데이터가 지나는 곳과 확인할 값 |
|---|---|
| 월드가 밀리거나 높이가 다름 | [기준 manifest](../Resource/Scenes/PracticeTerrain/Cooked/Sections_2048/terrain.xml)의 최소 샘플은 −8192다. 월드 X/Z = 원점 + 샘플 좌표 × 0.5m이므로 범위는 −4096~4096m다. 높이(m) = −16 + 768 × 원본 Gray16 / 65535. Archive 경로는 manifest 폴더 기준이다. |
| 이동 후 저해상도만 남음 | [Terrain.cpp](../Terrain.cpp)에서 TerrainWorld::open → 주변 3×3 Section의 Overview → 가까운 상세 타일 읽기를 추적한다. [SceneManager](../SceneManager.cpp#L674)가 높이 R16_UNORM과 법선 RG16_SNORM 아틀라스, 페이지 테이블을 만들고 prepareTerrainStreaming에서 갱신한다. |
| 경계에서 틈이나 튐 | [Terrain.hlsl](../Resource/Material/Terrain.hlsl)의 SampleTerrainStreamRelative에서 Section 슬롯·LOD·타일 좌표로 페이지를 읽는다. 페이지가 가리키는 캐시 슬롯과 논리 타일은 별개다. Overview에서 상주 상세 데이터로 섞는 가중치와 이웃 경계를 본다. [TerrainClipMap.hlsl](../Resource/Material/TerrainClipMap.hlsl)에서 부모 격자 모핑을 확인한다. |

**재현**　ForestValley에서 지면 위로 올라가 Debug 좌표를 보며 Z를 유지하고 X=1024m를 천천히 통과한다. Section 한 변은 2048셀 × 0.5m다. 빠르게 되돌아온 뒤 멈춰 상세가 다시 채워지는지, 틈·법선 이음선·잔디 뿌리 들뜸이 남는지 확인한다. 작은 Grid 장면만으로는 Clipmap 전환을 검증할 수 없다.

<a id="grass"></a>
## 4. 절차적 잔디

[ForestValley의 Grass](../Resource/Scenes/ForestValley.xml#L5)는 X/Z 각각 0~2047m 구간에만 [배치 맵](../Resource/Scenes/ForestValleyMeadowGrassPlacement.png)을 적용한다. FoliageTest 목초는 GLB 배치이므로 GrassPatch 수정 확인에는 ForestValley를 쓴다.

- [loadLevel](../SceneManager.cpp#L497)에서 PlacementMap, MapOriginX/Z, 양수 MapWidth/Depth를 읽는다. 범위를 생략하면 지형 전체다. TileGridSide 허용값은 32, 64, 96, 128이다.
- [drawGrass](../SceneRenderer.cpp#L2027)가 카메라 주변 타일과 맵 범위를 정해 바인딩한다. [GrassPatch.hlsl](../Resource/Material/GrassPatch.hlsl#L115)은 R을 생성 확률로 쓰고 지형 높이·경사·거리로 거른다. 알파에 의한 높이 배율은 `lerp(1, A, HeightMaskStrength)`다. 강도 범위는 0~1이며 기본값 0이다. AlbedoScale 기본값은 1이다.
- **확인**　복사본의 AlbedoScale을 0.64에서 0으로 낮춰 절차적 풀을 구별한 뒤 복원한다. HeightMaskStrength를 1과 0으로 비교한다. 알파가 1인 지점은 높이가 같다. 바람은 풀 끝의 휨, 거리 전환은 옆걸음 중 무늬와 뿌리 고정 여부를 본다. 풀이 전혀 없으면 맵 범위 → R → 경사·높이 제거 조건 → 거리 감쇠 순으로 본다.

<a id="model"></a>
## 5. 모델을 가져오고 애니메이션 확인하기

**관찰 위치**　[GameModule::initialize](../GameModule.cpp#L28)가 테스트 정적 메시와 YBot을 모두 (0, 0, 5)에 만든다. FoliageTest 시작점에서는 멀다. [MyTest](#level)의 Camera를 위치 (0, 1.5, 0), 목표 (0, 1, 5)로 바꿔 실행한다. 두 모델이 겹치면 GameModule에서 한쪽의 X를 옮겨 빌드한다. 이 위치는 테스트용 제안이다.

| 추가할 대상 | 작성·연결 순서 | 첫 검증 |
|---|---|---|
| 반복 배치할 GLB | [Vegetation.xml](../Resource/Scenes/FoliageTest/Vegetation.xml)의 Model Path와 Instance를 복사본에서 교체한다. [SceneObjectManager](../SceneObjectManager.cpp#L149)가 파일 확장자로 로더를 고른다. | 1개부터 띄운다. GPU 탭에서 인스턴스 수와 가시 청크를 확인한다. |
| 개별 정적 메시 | Blender에서 .dm 내보내기 → [StaticMeshStandard.xml](../Resource/Object/ModelProperty/StaticMeshStandard.xml) 복사 → createStaticMeshSceneObject에 두 경로 전달 → set_worldTransform | `_diffuseTexture`를 구분되는 텍스처로 바꾸고 UV와 서브메시 순서를 본다. |
| 스킨 메시 | [YBot.xml](../Resource/Character/Appearance/YBot.xml) 복사 → Skeleton, AnimationSet, ModelDataArr의 Count와 각 Model·ModelProperty 지정 → createCharacter에 새 Appearance 경로 전달 | Idle 한 주기를 보고 마지막 프레임에서 처음으로 넘어갈 때 관절이 튀는지 확인한다. |

**Blender 5.2 이상**　`DKBlenderAddnos` 폴더에서 `python build_addon.py` 실행 → Preferences → Add-ons → Install from Disk에서 `dist/dk_exporter.zip` 설치·활성화 → Object Mode에서 메시 선택 → File → Export → DuckingEngine. 캐릭터는 Character Bundle로 .dc, .skeleton.xml, .animation.xml을 함께 다시 출력한다. 기존 메시와 새 본 순서를 혼용하지 않는다. [내보내기 규약과 제한](../DKBlenderAddnos/README.md)

**재질 변경**　[MaterialDefinition.xml](../Resource/Material/MaterialDefinition.xml)은 재질 정의 목록이다. [StaticMeshStandard 재질](../Resource/Material/StaticMeshStandard.xml)의 매개변수 이름과 타입을 모델별 ModelProperty에서 맞춘다. SubMeshArr Count와 순서는 내보낸 메시 기준이다. 값이 안 넘어가면 [ModelProperty.cpp](../ModelProperty.cpp) → [Material.cpp](../Material.cpp) → [StaticMeshStandard.hlsl](../Resource/Material/StaticMeshStandard.hlsl) 순서로 추적한다.

**애니메이션 수정**　현재 AnimationSet은 단일 클립 경로다. [createCharacter](../SceneObjectManager.cpp#L908) → [SkinnedMeshComponent](../SkinnedMeshComponent.cpp#L101)에서 시간 누적과 반복, 두 프레임 보간, 부모 자세 합성, 역바인드 적용 → [SkeletonConstantBuffer 바인딩](../SceneRenderer.cpp#L1969) → [스키닝 셰이더](../Resource/Material/SkinnedMeshStandard.hlsl) 순서다. 정지하면 `_animationTime`과 frame/nextFrame을, 뒤틀리면 본 이름·트랙 대응과 `_inverseBindPose`를 먼저 검사한다.

<a id="sky"></a>
## 6. 대기·구름·그림자 조정

상단 **Inspector**를 연다. 비교 전에는 Image의 EV와 태양 각도를 기록한다. 각 항목은 실행 중 조절값이다. 재현에 필요한 수치는 따로 남긴다.

| Inspector 위치 | 조작과 판정 | 구현 위치 |
|---|---|---|
| Scene → Surface / Orbit | 같은 태양 설정에서 지평선과 궤도의 대기 가장자리를 비교한다. Altitude 표시는 km다. | [시점 계산](../SceneRenderer.cpp#L1309), [구면 교차](../Resource/Material/Atmosphere/AtmosphereGeometry.hlsl) |
| Scene → Shape & scale | 반경을 조절한 뒤 Fit atmosphere to density profile로 밀도에 맞춘다. 기준값은 Reset Earth atmosphere로 복원한다. | [Scene 설정](../SceneRenderer.cpp#L1326) |
| Light → Sun | Sun angle (deg)로 역광을 만든다. Solar irradiance는 조명 세기, Disk radius와 brightness는 태양 원반을 조절한다. Foliage transmission을 켜고 꺼서 잎 뒷면을 비교한다. | [GBuffer.hlsl](../Resource/Material/GBuffer.hlsl) |
| Light → Scattering | Rayleigh와 Mie를 하나씩 조절해 하늘색·태양 주변 번짐·먼 능선 대비를 본다. Multiple scattering과 Sky lighting을 바꿀 때 그늘 밝기도 비교한다. | [다중 산란](../Resource/Material/Atmosphere/AtmosphereMultipleScatteringCS.hlsl), [하늘 조명](../Resource/Material/Atmosphere/AtmosphereSkyLightingCS.hlsl) |
| Light → Volumetric clouds | Enabled를 켜고 Coverage를 0에서 올린다. Wind XZ(m/s)를 바꿔 구름과 그림자 이동을 본다. Cloud layer는 층 내부, Above clouds는 위에서 내려다본다. | [노이즈](../Resource/Material/Atmosphere/CloudNoiseCS.hlsl), [구름](../Resource/Material/Atmosphere/AtmosphereClouds.hlsl), [구름 그림자](../Resource/Material/Atmosphere/AtmosphereCloudShadowCS.hlsl) |
| Light → Surface to atmosphere | Sun shadow strength와 Reflected light strength를 한 번에 하나씩 0으로 내려 직사 그림자와 지면 반사 영향을 구분한다. Shadow bias(m)를 조절하며 접촉부 뜸과 표면 줄무늬를 본다. | [4개 캐스케이드](../Resource/Material/ShadowCascades.hlsl), [지면 반사](../Resource/Material/Atmosphere/AtmosphereSurfaceBounceCS.hlsl) |
| Light → Gas absorption layers | Earth ozone example (layer 0)을 적용하고 Amount를 바꿔 낮은 태양 각도에서 색 변화를 본다. 흡수 RGB 단위는 1/km다. | [흡수 레이어 UI](../SceneRenderer.cpp#L1453) |
| Light → Sampling quality | 같은 시점에서 Low와 Production의 경계 노이즈·띠·GPU ms를 비교한다. Production에서 View work budget과 투과율 LUT 예산을 각각 바꾼다. | [샘플링 설정](../SceneRenderer.cpp#L1477), [투과율 LUT](../Resource/Material/Atmosphere/AtmosphereTransmittanceCS.hlsl) |

**시점 이동 중만 흔들리면** [Camera의 double 월드 좌표](../Camera.cpp#L22) → [updateAtmosphereCamera 및 prepareShaderData](../SceneRenderer.cpp#L863) → [공유 상수](../Resource/Material/ShaderStructures.h) → [대기 합성](../Resource/Material/Atmosphere/Atmosphere.hlsl) 순으로 고도와 상대 좌표를 비교한다. **값을 바꿔도 이전 화면이 남으면** [리로드 시 무효화 처리](../SceneRenderer.cpp#L1161)를 본다. 투과율이 바뀌면 다중 산란과 하늘 조명도 갱신되어야 한다.

<a id="image"></a>
## 7. 수면과 최종 화면

**Ocean**　[MyTest](#level)에서 위치 (20, 8, 10), 목표 (20, 0, 30)으로 수면을 내려다본다. FoliageTest의 지형이 원점에서 떨어져 있어 확인하기 좋다. Scene → Local geometry region → Enable demo geometry를 켠다. Scene → Ocean → Height scale을 0으로 낮춘 뒤 원래 값으로 복원해 파고와 법선 변화를 구분한다.

[loadOcean](../SceneManager.cpp#L92)이 격자와 버퍼를 만든다. [OceanRenderPass](../SceneRenderer.cpp#L2460)는 초기 스펙트럼 → 시간별 UpdateSpectrum → 두 텍스처를 번갈아 사용하는 가로·세로 IFFT → [높이 변환](../Resource/Material/Ocean/OceanSurfaceCS.hlsl) → 법선 → RenderOcean 순서다. 파도가 멈추면 시간 상수와 읽기·쓰기 인덱스, 파고만 이상하면 `_heightScale`을 본다.

**Image**　밝은 태양이나 F2 효과를 기준으로 Bloom Intensity를 0으로 내리고 Exposure compensation을 +1 EV 바꾼다. 톤 매핑 직전 HDR 값이 두 배가 된다. EV를 복원하고 Intensity를 올린 다음 Threshold로 번질 밝기, Radius(px)로 폭을 조절한다. [Bloom.hlsl](../Resource/Material/Bloom.hlsl) → [FinalOutput.hlsl](../Resource/Material/FinalOutput.hlsl)의 노출·ACES 근사·sRGB 변환 순서다.

<a id="effect"></a>
## 8. 이펙트 미리보기와 이벤트 연결

현재 작업 트리의 [Effect 리소스](../Resource/Effect)와 [Effect.hlsl](../Resource/Material/Effect.hlsl)이 필요하다. 게임 창에 포커스를 주고 한 번씩 누른다. 키 입력은 미리보기용이며 전투 판정을 발생시키지 않는다.

| 키 | 실행 내용 | 테스트할 값 |
|---|---|---|
| F2 | 전방 4m [Parry](../Resource/Effect/Parry.xml) | Glow, Ring, Flare의 밝기와 AgeRange별 출현 시점 |
| F3 | 전방 5m 기준, 지형 경계 안의 [LandingDust](../Resource/Effect/LandingDust.xml) | 4×4 플립북, TerrainAligned, 지면과 만나는 DepthFadeWorld |
| F4 | 전방 4m에서 우측 위로 [Blood](../Resource/Effect/Blood.xml) | 방향과 시간에 따른 분산·소멸 |
| F5 | 누른 순간의 카메라 기준 [SwordTrail](../Resource/Effect/SwordTrail.xml) | 리본 폭, 양 끝 색, 표본 추가가 끝난 뒤 잔상 소멸 |

1. 새 효과는 유사한 XML을 복사한다. DurationSeconds는 초, FadeStartRatio는 사라지기 시작하는 비율이다. [loadEffect](../ResourceManager.cpp#L166)가 경로별로 캐시하므로 XML 변경 후에는 재실행한다.
2. [미리보기 호출부](../SceneRenderer.cpp#L1200)의 위치와 방향 대신 실제 이벤트의 월드 위치·방향을 [playEffect](../SceneRenderer.h#L38)에 전달한다. 새 XML은 호출 경로도 연결해야 한다.
3. 연속 궤적은 beginRibbon으로 받은 ID에 appendRibbonSample로 안쪽·바깥쪽 월드 좌표를 계속 추가한다. 순서를 유지한다. 표본 추가를 멈추면 각 표본의 수명이 끝나며 사라진다.
4. [prepareRibbons와 렌더링](../SceneRenderer.cpp#L2431) → AtmosphereRenderPass 안의 EffectPipeline → Bloom 순으로 확인한다. 카메라를 돌려 깊이 가림과 잔상 끊김도 확인한다.

<a id="frame"></a>
## 9. 한 프레임 추적과 기능 추가

**시작**　[main.cpp](../main.cpp#L76) 인수 → [Application.cpp](../Application.cpp#L84) 레벨 존재 검사 → [DuckingEngine::Initialize](../DuckingEngine.cpp#L84) 입력·카메라·렌더러 초기화 → [GameModule](../GameModule.cpp#L14) Ocean, 레벨, 하늘, 후처리, 테스트 오브젝트 생성.

**매 프레임**　[DuckingEngine::Update / Render](../DuckingEngine.cpp#L131)에서 대기 카메라 갱신 → 입력 → 카메라 → 오브젝트 → UI → prepareShaderData → updateRender → endRender로 진행한다. 새 게임 로직은 필요한 입력과 오브젝트 갱신 순서를 확인해 Update에 연결한다. 업로드는 updateRender가 끝나기 전에 마친다.

| 실행 단계 | 기록하는 데이터 | 다음 사용처 |
|---|---|---|
| 구름·대기 사전 계산, 그림자 캡처 | 구름 노이즈와 그림자, 투과율·다중 산란 LUT, 캐스케이드, 지면 반사, 하늘 조명 | 디퍼드 조명과 대기 합성. 캐시 상태에 따라 일부 계산을 건너뛴다. |
| OceanRenderPass → MainRenderPass | GBuffer의 Albedo, Normal, Material, Depth. 지형·정적 메시·스킨 메시·잔디가 참여한다. | GBufferRenderPass가 조명을 계산한다. 로컬 장면이 꺼지면 MainGeometryClearPass를 사용한다. |
| GBufferRenderPass → AtmosphereRenderPass | Lighting → 대기·구름·이펙트까지 합친 HDR Atmosphere | Bloom 또는 최종 출력 |
| BloomHorizontal → BloomVertical | 수평 결과는 사용이 끝난 Lighting 타깃을 재사용한다. 수직 결과는 원본 HDR과 합친 Bloom이다. | [최종 패스](../SceneRenderer.cpp#L2711)가 Intensity > 0이면 Bloom, 그 외에는 Atmosphere를 읽어 BackBuffer에 출력한다. |

**새 패스 추가 순서**　[XML](../Resource/RenderPass/RenderPassGroup.xml)에 타깃·패스·파이프라인·진입점을 정의한다 → [initialize_renderPassHandles](../SceneRenderer.cpp#L123)에서 이름으로 찾고 타깃 규격을 검사한다 → [updateRender](../SceneRenderer.cpp#L2431)의 생산자와 소비자 사이에 실행을 연결한다 → [RenderModule](../RenderModule.cpp)에서 리소스 상태 전환과 SRV/UAV 바인딩을 확인한다. **실행 순서는 C++에서 결정한다.** XML에만 추가하면 실행되지 않는다.

**새 상수 추가**　[ShaderStructures.h](../Resource/Material/ShaderStructures.h)와 [ShaderBindings.h](../Resource/Material/ShaderBindings.h)에서 공용 정의를 찾는다. CPU와 HLSL 이름·단위·배치를 일치시키고 sizeof·offsetof·static_assert로 검증한다. prepareShaderData에서 채운 값이 해당 패스의 상수 버퍼나 루트 상수로 전달되는지 확인한다. 캐시된 결과에 영향을 주면 갱신 조건도 수정한다.

**실험 기능**　Debug → Experimental ray tracing의 Sampling, Integrator와 [RaytracingRenderer](../RaytracingRenderer.cpp)는 존재한다. 현재 [updateRender](../SceneRenderer.cpp#L2443)의 dispatchRay 호출은 주석 처리되어 있어 UI 변경만으로 패스 트레이싱 결과가 나오지 않는다. 재개 시 디바이스 지원 여부, 가속 구조 갱신, dispatch, 출력 연결 순으로 확인한다.

<a id="debug"></a>
## 10. 변경 반영과 문제 진단

| 바꾼 대상 | 적용 방법 |
|---|---|
| Inspector 설정 | 실행 중 확인한다. 재시작 전 수치를 기록한다. |
| 기존 HLSL 연산 | Debug 빌드 → Inspector → Debug → Reload shaders. 다음 UI 갱신에서 Shaders reloaded / No pipeline changes / 실패 메시지를 확인한다. 실패하면 VS 출력에서 첫 컴파일 오류를 찾는다. [ShaderCompiler](../ShaderCompiler.cpp#L453)는 Resource/.shader-cache를 사용한다. |
| 레벨·배치·재질·효과 XML, 텍스처, 패스 구성 | 저장 후 재실행한다. 지형 원본 변경은 Cooker로 먼저 생성·검증한다. |
| C++ 또는 CPU·GPU 공용 헤더 | 엔진을 다시 빌드하고 실행한다. 패스와 바인딩이 함께 바뀌면 초기화부터 추적한다. |

| 증상 | 처음 볼 곳 |
|---|---|
| 시작 직후 종료 | [레벨 경로 검사](../Application.cpp#L84) → 실행 폴더의 D3D12 및 DXC DLL → [Debug의 D3D12EnableExperimentalFeatures 반환값](../RenderModule.cpp#L627) → 장치 생성 → 렌더 패스 초기화 순으로 첫 실패 위치를 찾는다. |
| 하늘만 보임 | Debug 위치 확인 → Scene의 Enable demo geometry 확인 → 레벨 Camera가 있으면 재실행 → [`_renderLocalScene` 판정](../SceneRenderer.cpp#L896) 확인. |
| 셰이더가 잘못된 좌표를 읽음 | VS 출력에서 [reportGpuAssert](../RenderModule.cpp#L2024)의 기록과 [진단 포맷](../GpuAssertDiagnostics.h)을 본다. 먼저 CPU의 인덱스·업로드 크기·바인딩을 검증하고 [GPUASSERT](../Resource/Material/Assert.hlsl)로 셰이더에서 검출한다. |
| 위치·방향이 의심됨 | Debug에서 [EditorDebugDrawManager](../EditorDebugDrawManager.h#L30)의 addSphere와 addLine에 월드 좌표를 전달한다. prepareShaderData 전에 등록하고 지속 표시하려면 매 프레임 등록한다. |
| 프레임이 느림 | 상단 fps에 마우스를 올려 전체 프레임 시간을 읽는다. GPU 탭에서 Reset peaks 후 Scope를 펼쳐 GPU(ms)와 Peak(ms)를 확인한다. 부모와 자식 시간을 중복 합산하지 않는다. Static placements의 draws·instances·Visible chunks·triangles도 함께 기록한다. |

### 작업을 마치기 전

1. 같은 빌드·해상도·품질·시점에서 초기 로딩이 끝난 뒤 변경 전후를 비교한다. 멈춘 화면과 전진·옆걸음·급회전 중 화면을 모두 본다.
2. [Forest Showcase 00:13](https://www.youtube.com/watch?v=uR5EvBWxN14&t=13s)은 풀 밀도와 숲 경계, [00:35](https://www.youtube.com/watch?v=uR5EvBWxN14&t=35s)는 잎 그림자와 그늘, [01:12](https://www.youtube.com/watch?v=uR5EvBWxN14&t=72s)는 흐린 날의 대비, [01:43](https://www.youtube.com/watch?v=uR5EvBWxN14&t=103s)은 능선의 거리감을 비교한다. 비 장면은 시각 목표이며 현재 조작 메뉴에 강우 스위치는 없다.
3. 아래 한 줄을 작업 기록에 남긴다. 다음 작업 때 같은 명령과 카메라부터 복원한다.

| 날짜·커밋 | 실행 명령·레벨 | 위치·목표점·태양·EV | 변경한 값 | 정지·이동 결과 | GPU ms / Peak | 다음 중단점 |
|---|---|---|---|---|---|---|
| | | | | | | |

[기능별 바로가기로 돌아가기](#index)
