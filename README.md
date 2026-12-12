# Veyra for Radeon

**Radeon 환경에 맞춰 화질 처리·안정성·실행 구성을 추가 최적화한 Veyra 기반 비공식 포크입니다.**

**원본 Veyra도 AMD/Radeon을 지원하며, [AMD용 설치 파일과 포터블 ZIP](https://github.com/Likely7/Veyra-NRVideo/releases/tag/v2.2.5)을 제공합니다.** 이 수정판은 원본의 Radeon 지원을 기반으로 NR 다중 레이어 처리와 NR·HDR·프레임 생성의 연동을 조정하고, Radeon용 실행 구성과 로컬 모델 연결을 정리한 버전입니다. 다중 레이어 NR 등 원본에 있던 기능의 기반과 기여는 원본 프로젝트에 있습니다.

원본 Veyra 프로젝트의 공식 배포판이 아니며, AMD 또는 NVIDIA의 공식 제품도 아닙니다.

이번 버전은 **1.0.5 · Radeon**입니다. Windows x64용 실험 버전이며, [Releases](https://github.com/iamchobosalsal/Veyra-for-Radeon/releases)에서 프로그램과 대응 소스를 제공합니다.

[**프로그램 ZIP 다운로드 · Windows x64**](https://github.com/iamchobosalsal/Veyra-for-Radeon/releases/download/v1.0.5/Veyra-Radeon-1.0.5-AMD-win64-portable.zip) · [릴리스 설명 및 소스](https://github.com/iamchobosalsal/Veyra-for-Radeon/releases/tag/v1.0.5)

실행하려면 위 프로그램 ZIP을 받으세요. 저장소의 **Code → Download ZIP**과 `corresponding-source.zip`은 개발용 소스입니다.

[사진으로 따라 하는 한국어 매뉴얼 (HTML)](https://github.com/iamchobosalsal/Veyra-for-Radeon/releases/download/v1.0.5/Veyra-Radeon-Guide.ko.html)을 내려받아 브라우저에서 열면 설치, 캡처 카드 연결, NR 레이어와 프레임 생성 설정을 화면별로 따라갈 수 있습니다.

### 2026-12-12 · 1.0.5 변경 사항

- Veyra 2.2.5 기반으로 Radeon NR과 캡처 미리보기를 통합했습니다. 앱에는 <code>2.2.5-radeon</code>으로 표시됩니다.
- SDR에서 같은 크기의 Small 레이어 3개를 기본 스타일로 사용할 때 마지막 단계의 보정을 조정했습니다. 네 번째 모델을 실행하는 비용을 들이지 않고 4단의 명암에 더 가깝게 표현합니다. 4단은 기존 처리 방식을 유지합니다.
- 어두운 부분의 윤곽을 보존하고 피부와 차체에 얼룩이 두드러지는 현상을 줄였습니다. Radeon AI PRO R9700의 NR 장치 선택도 수정했습니다.

**검증한 설정**은 SDR, NR Small 1080p 3개, 기본 스타일, 강도 1.00, 출력 안정화 80%입니다. 각 레이어의 개별 보호·교정·미세 조정 기능은 꺼 두세요. 3단 보정은 조건이 맞으면 자동으로 적용됩니다. 4단 또는 사용자 지정 효과를 쓰는 경우 이 추가 보정이 작동하지 않을 수 있습니다.

[검증 조건과 3단·4단 비교](docs/radeon/RELEASE_1.0.5_VALIDATION.md)

### 2026-12-03 · 1.0.4 변경 사항

- SDR 다중 레이어 NR에서 피부와 차체 도장의 잔얼룩을 줄이고, 원본에 보이는 윤곽과 머리카락을 조금 더 또렷하게 살렸습니다. 움직일 때 이전 프레임의 무늬가 남는 현상도 줄였습니다.
- 고주사율 화면에서 RIFE 2배를 켰을 때 준비된 프레임을 조금 더 일찍 표시합니다. RX 9070 XT·240 Hz에서 4K 게임 녹화 영상으로 검증했습니다. [측정 조건과 결과](docs/radeon/RELEASE_1.0.4_VALIDATION.md)

### 2026-12-01 · 1.0.3 변경 사항

- 라데온 NR 기본 스타일에서 3단을 켰을 때 피부와 옷 위로 넓게 뜨던 광택을 줄였습니다. SDR에서 같은 해상도의 NR 레이어를 연속으로 쌓으면 세 번째 레이어를 켜도 두 번째 레이어가 같은 방식으로 처리됩니다.
- 움직이는 얼굴과 옷감의 결을 보존하도록 프레임 사이의 보정을 조정했습니다. 기존 NR 설정으로 적용되며, 색상 프리셋을 추가로 선택할 필요가 없습니다. [검증 조건과 결과](docs/radeon/RELEASE_1.0.3_VALIDATION.md)

### 2026-11-30 · 1.0.2 변경 사항

- 내장 그래픽과 외장 Radeon이 같은 이름의 인코더를 제공할 때, 화면 처리에 쓰는 GPU를 먼저 선택합니다. RX 9070 XT에서 4K H.264와 HEVC 녹화가 시작되고 영상과 소리가 MP4에 저장되는 것을 확인했습니다.
- 새로 설치하면 **맑은 햇빛**이 바로 적용됩니다. 색온도는 −13, 노란색 채도는 −18, 밝은 영역은 +8입니다. 기존에 저장한 색상과 켜기·끄기 선택도 복원합니다.
- SDR 두 레이어 NR에서 하늘색과 그림자 밝기를 원본에 가깝게 유지하고, 얼굴에 비치는 빛과 주름의 명암을 살렸습니다. RIFE 2배 보간은 움직이는 윤곽을 합성하는 방식을 조정했습니다. [1.0.2 검증 기록](docs/radeon/RELEASE_1.0.2_VALIDATION.md)

NR Small·Original 모델과 공용 실행 자산은 계속 포함합니다. 새 폴더에 압축을 풀면 앱이 동봉 모델을 자동으로 찾습니다. 이전 모델 미포함 소형 ZIP을 받았다면 현재 프로그램 ZIP을 다시 받아 주세요.

## 이전 1.0.1의 변경 사항

- **두 레이어 NR 안정화:** 첫 레이어의 입력을 기준으로 프레임 사이의 변화를 구분해, 피부와 밝은 표면의 흔들림을 줄이고 두 번째 모델이 복원한 세부 표현을 유지합니다. 기존 강도·해상도·색상 설정을 낮추는 방식으로 수정하지 않았습니다.
- **HDR 밝기·색상 수정:** 색상 한 채널의 밝기를 과도하게 증폭하던 처리를 수정했습니다. 대비를 바꿔도 설정한 흰색 최대 밝기와 중간 회색 기준을 유지합니다.
- **새 설치 실행 수정:** 이전 패키지의 오래된 셰이더 컴파일러를 교체했습니다. 셰이더 캐시가 없는 상태에서 NR 두 레이어·RIFE 2배·HDR을 함께 실행해 확인했습니다.

두 레이어 NR 개선은 SDR 처리에서 인접한 두 NR 레이어의 해상도가 같고, 레이어별 시간 안정화·보호 영역이 꺼진 구성에 적용됩니다. NR 뒤에 Video HDR을 적용하는 구성도 포함합니다. 세 레이어 이상이나 다른 처리 순서까지 동일한 개선 폭을 보장하는 것은 아닙니다.

## 다운로드 전에 확인해 주세요

**FSR 3.1.4 초해상도·프레임 생성과 RIFE 2배 프레임 보간을 함께 제공합니다.** 공개 MIT 소스로 직접 빌드한 FSR 실행 라이브러리를 포함하며, 설정에서 **FSR 3 프레임 생성** 또는 **RIFE 2배**를 선택할 수 있습니다. 두 알고리즘을 동시에 중첩한다는 뜻은 아닙니다.

**NR Small·Original 모델과 공용 자산을 포함합니다.** 원본 Veyra AMD 공개 패키지의 모델 구성을 보존하며, 새 설치에서 기존 Veyra 폴더를 찾아 연결할 필요가 없습니다. 모델의 출처·해시는 [NR 자산 출처](docs/radeon/NR_BUNDLE_PROVENANCE.md)에 기록합니다.

| 기능 | 이번 프리뷰 구성 |
|---|---|
| 4K 캡처 입력·재생·색상 조정 | 포함 |
| Radeon Video HDR 처리 | 포함 |
| RIFE 4.22 Lite / DirectML 2배 프레임 보간 | 구현과 모델 포함 |
| FSR 3.1.4 초해상도·FSR 3 프레임 생성 | MIT 소스로 빌드한 실행 라이브러리 포함 |
| NR 여러 레이어·레이어별 강도 | 호스트·Small/Original 모델·공용 자산 포함 |
| FSR 4 ML 초해상도·ML 프레임 생성 | 미포함 |
| NVIDIA 전용 실행 구성요소 | 미포함 |

FSR과 RIFE는 서로 다른 프레임 생성 방식입니다. RIFE 구현은 NVIDIA DLSS Frame Generation과 같은 구현을 뜻하지 않습니다. FSR 라이브러리는 SDK 1.1.4의 FSR 3.1.4 구성으로, 내부 프레임 생성 모듈 버전이 `1.1.3`으로 표시될 수 있습니다.

## 실행

1. 프로그램 ZIP 전체를 **새 폴더**에 풉니다.
2. 최상위 폴더의 **`Veyra.exe`**를 실행합니다.
3. 캡처 장치와 오디오 입력을 선택합니다. 개인 장치 설정·계정·녹화 영상은 배포본에 포함하지 않습니다.
4. 모델 확인이 끝나면 상단의 **Radeon NR + RIFE**를 눌러 적용합니다. 모델은 자동으로 인식되며 별도 폴더 선택이 필요하지 않습니다.
5. NR·FSR·RIFE 파일을 일부만 복사하지 말고 ZIP 전체를 유지해 주세요. **NR 모델 연결**이 계속 표시되면 압축 해제 누락 여부를 확인합니다.

Small 성능 모드도 1080p 초기화에 Original 모델을 사용하므로 두 모델을 함께 제공합니다. 동봉 모델은 설치 폴더를 옮겨도 자동 인식합니다. 별도 모델을 쓰려는 경우에만 **NR 화질 개선 → 폴더 선택**을 이용합니다. 직접 지정한 외부 경로는 동봉 모델보다 우선하며, 실행 중 모델을 바꾸면 재시작이 필요합니다.

Windows x64와 D3D12 지원 GPU 환경을 대상으로 합니다. NR은 호환 RX 9000/RDNA 4 GPU와 AMD 드라이버가 필요하며 별도 HIP SDK 설치는 요구하지 않습니다. 모든 Radeon 세대·드라이버·캡처보드 조합에서 검증한 버전은 아닙니다. 우선 NR/FG를 켜기 전 입력과 오디오가 정상인지 확인하고, 필요한 효과를 차례로 켜 주세요.

## NR 레이어 비교

**노말(NR 끔)·NR 레이어별 실제 플레이 화면**입니다. 이미지는 편집·재압축 없이 원본 PNG 그대로 올렸으며, 각 이미지를 누르면 전체 해상도로 볼 수 있습니다.

각 화면은 별도로 촬영해 포즈·구도·촬영 시점이 조금 다릅니다. 레이어별 강도 등 세부 설정은 기록되지 않은 참고용 비교이며, 아래 이미지는 1.0.1 깜빡임 수정 전의 기존 예시입니다. 1.0.1의 동일 입력 비교 결과는 [검증 기록](docs/radeon/RELEASE_1.0.1_VALIDATION.md)을 참고해 주세요.

**정면: 노말 / NR 1·2·3레이어**

| 노말 · NR 끔 | NR 1레이어 |
|---|---|
| [![정면 노말 · NR 끔](https://raw.githubusercontent.com/iamchobosalsal/Veyra-for-Radeon/main/docs/images/nr-comparison/front-normal.png)](https://raw.githubusercontent.com/iamchobosalsal/Veyra-for-Radeon/main/docs/images/nr-comparison/front-normal.png) | [![정면 NR 1레이어](https://raw.githubusercontent.com/iamchobosalsal/Veyra-for-Radeon/main/docs/images/nr-comparison/front-nr-layer-1.png)](https://raw.githubusercontent.com/iamchobosalsal/Veyra-for-Radeon/main/docs/images/nr-comparison/front-nr-layer-1.png) |
| **NR 2레이어** | **NR 3레이어** |
| [![정면 NR 2레이어](https://raw.githubusercontent.com/iamchobosalsal/Veyra-for-Radeon/main/docs/images/nr-comparison/front-nr-layer-2.png)](https://raw.githubusercontent.com/iamchobosalsal/Veyra-for-Radeon/main/docs/images/nr-comparison/front-nr-layer-2.png) | [![정면 NR 3레이어](https://raw.githubusercontent.com/iamchobosalsal/Veyra-for-Radeon/main/docs/images/nr-comparison/front-nr-layer-3.png)](https://raw.githubusercontent.com/iamchobosalsal/Veyra-for-Radeon/main/docs/images/nr-comparison/front-nr-layer-3.png) |

**뒷모습: 노말 / NR 1·2레이어**

| 노말 · NR 끔 | NR 1레이어 | NR 2레이어 |
|---|---|---|
| [![뒷모습 노말 · NR 끔](https://raw.githubusercontent.com/iamchobosalsal/Veyra-for-Radeon/main/docs/images/nr-comparison/rear-normal.png)](https://raw.githubusercontent.com/iamchobosalsal/Veyra-for-Radeon/main/docs/images/nr-comparison/rear-normal.png) | [![뒷모습 NR 1레이어](https://raw.githubusercontent.com/iamchobosalsal/Veyra-for-Radeon/main/docs/images/nr-comparison/rear-nr-layer-1.png)](https://raw.githubusercontent.com/iamchobosalsal/Veyra-for-Radeon/main/docs/images/nr-comparison/rear-nr-layer-1.png) | [![뒷모습 NR 2레이어](https://raw.githubusercontent.com/iamchobosalsal/Veyra-for-Radeon/main/docs/images/nr-comparison/rear-nr-layer-2.png)](https://raw.githubusercontent.com/iamchobosalsal/Veyra-for-Radeon/main/docs/images/nr-comparison/rear-nr-layer-2.png) |

## 알려진 제한

- 두 레이어 NR의 깜빡임은 검증한 실내·실외 장면에서 줄었지만, 모든 장면·레이어 구성에서 완전히 없어졌다는 뜻은 아닙니다. 인물의 미세 질감은 NVIDIA 기준 출력과 차이가 남아 있습니다.
- NR 강도가 여러 레이어에 누적되면 뿌옇거나 질감이 부드러워질 수 있습니다. 레이어별 강도로 조절할 수 있습니다.
- FG는 화면의 중간 프레임을 만드는 기능입니다. 게임의 실제 입력 응답률을 높이지 않으며 처리 지연이 추가될 수 있습니다.
- 화질·속도는 모델, 처리 해상도, 레이어 수, 드라이버와 출력 조건에 따라 다릅니다. 이 버전은 다른 GPU에서의 성능이나 NVIDIA와 동일한 화질을 보장하지 않습니다.

## 업데이트와 설정 보존

**현재 버전은 자동 업데이트 확인·다운로드·설치를 모두 끈 상태입니다.** 원본 Veyra의 새 릴리스가 이 수정판 위에 자동으로 설치되지 않습니다.

Radeon용 새 버전은 위 Releases에서 확인하고 **별도 폴더에 설치**해 주세요. 기존 버전과 설정을 보관한 뒤 새 버전을 확인하는 방식입니다. 원본 Veyra 패키지를 기존 Radeon 폴더에 덮어쓰면 수정 기능이 바뀔 수 있습니다.

원본 업데이트는 변경 내용을 병합하고 Radeon에서 검증한 뒤 별도 릴리스로 제공합니다. 아직 나오지 않은 원본 버전과의 호환성까지 자동 보장하는 구조는 아닙니다.

- 프로그램: `versions/1.0.5/`
- 설정: `runtime_local/user-data-2.0.0/`
- 동봉 NR 모델: `versions/1.0.5/runtime/amd-nr/assets/`
- 선택한 모델 폴더 위치: `runtime_local/radeon/nr-assets-path.txt` (개인 로컬 파일, 배포본 제외)

Radeon 릴리스 태그는 `v1.0.5`입니다. 압축을 새 폴더에 풀고 최상위의 **Veyra.exe**를 실행하세요.

이전 버전의 측정값도 확인할 수 있습니다. [1.0.1 검증 기록](docs/radeon/RELEASE_1.0.1_VALIDATION.md) · [1.0.0 검증 기록](docs/radeon/RELEASE_1.0.0_VALIDATION.md)

## 원본 프로젝트에 감사드립니다

[Veyra](https://github.com/Likely7/Veyra-NRVideo)를 만들고 공개해 주신 [Likely7 님](https://github.com/Likely7)과 모든 기여자분께 진심으로 감사드립니다. 재생·캡처·영상 처리·사용자 인터페이스를 하나로 발전시켜 온 Veyra의 작업이 이 Radeon 개선의 출발점입니다. 기반이 되는 훌륭한 프로젝트가 없었다면 이 수정판도 시작할 수 없었습니다.

이 저장소는 원본의 성과를 존중하며 수정한 부분과 출처를 구분해 남깁니다. Lmxxf, RIFE, DirectML, Qt, FFmpeg 및 관련 오픈 소스 개발자와 테스트·번역·피드백에 참여한 분들께도 감사드립니다. 각 구성 요소의 저작권과 라이선스를 보존합니다.

## 소스와 라이선스

원본 Veyra의 [GPLv3 라이선스](LICENSE)와 [서드파티 고지](THIRD_PARTY_NOTICES.md)를 유지합니다. 수정 소스와 [빌드 안내](docs/radeon/BUILD_PUBLIC.md), 배포 파일별 라이선스·출처 목록을 제공합니다. 외부 라이브러리와 모델은 각 라이선스가 적용되며 Veyra의 GPL이 모든 자산의 배포를 허용하는 것은 아닙니다.

NR 자산은 원본 Veyra 2.2.0 AMD 공개 ZIP과 파일별로 대조하며 원본 고지를 보존합니다. Lmxxf의 MIT 라이선스는 NVIDIA 모델 가중치에 적용되지 않으며, 모델을 MIT 또는 GPL로 재라이선스하지 않습니다. FSR은 SDK 1.1.4의 MIT 소스로 빌드한 `amd_fidelityfx_dx12.dll`을 사용하며 대응 소스·수정 패치·빌드 방법을 제공합니다. FSR 4 ML은 동봉하지 않습니다.

버그 보고에는 버전·GPU·드라이버·입력 해상도/FPS·NR/FG/HDR 설정과 재현 순서를 적어 주세요. 계정 정보가 담긴 설정·로그는 공개하지 말아 주세요.
