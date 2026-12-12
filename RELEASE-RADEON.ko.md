## Veyra for Radeon 1.0.5

Windows x64용 비공식 포터블 사전 릴리스입니다. [원본 Veyra](https://github.com/Likely7/Veyra-NRVideo) 프로젝트와 기여자에게 감사드립니다.

### 이번 변경 사항

- Veyra 2.2.5 기반으로 Radeon NR과 캡처 미리보기를 통합했습니다. 앱에는 <code>2.2.5-radeon</code>으로 표시됩니다.
- SDR에서 같은 크기의 Small 레이어 3개를 기본 스타일로 사용할 때 마지막 단계의 보정을 조정했습니다. 네 번째 모델을 실행하는 비용을 들이지 않고 4단의 명암에 더 가깝게 표현합니다. 4단은 기존 처리 방식을 유지합니다.
- 어두운 부분의 윤곽을 보존하고 피부와 차체에 얼룩이 두드러지는 현상을 줄였습니다. Radeon AI PRO R9700의 NR 장치 선택도 수정했습니다.

**검증한 설정**은 SDR, NR Small 1080p 3개, 기본 스타일, 강도 1.00, 출력 안정화 80%입니다. 각 레이어의 개별 보호·교정·미세 조정 기능은 꺼 두세요. 3단 보정은 조건이 맞으면 자동으로 적용됩니다. 4단 또는 사용자 지정 효과를 쓰는 경우 이 추가 보정이 작동하지 않을 수 있습니다.

RX 9070 XT에서 같은 4K 입력을 재생했을 때 기존 3단은 34.7ms, 새 3단은 34.9ms, 기존 4단은 42.0ms가 걸렸습니다. 이는 입력 프레임별 처리 시간의 중앙값입니다. 컨트롤러에서 화면까지의 지연은 측정하지 않았습니다. [검증 조건과 결과](https://github.com/iamchobosalsal/Veyra-for-Radeon/blob/v1.0.5/docs/radeon/RELEASE_1.0.5_VALIDATION.md)

### 설치

1. **Veyra-Radeon-1.0.5-AMD-win64-portable.zip**을 내려받아 새 폴더에 모두 풉니다.
2. 최상위 **Veyra.exe**를 실행합니다. 이전 설정을 옮기려면 두 프로그램을 먼저 닫고 기존 폴더의 `runtime_local/user-data-2.0.0`을 새 폴더의 같은 위치에 복사합니다.
3. 설정 방법은 **Veyra-Radeon-Guide.ko.html**에서 확인할 수 있습니다. 수동 설치용으로 자동 업데이트는 꺼져 있습니다.

호환 Radeon RX 9000 계열에서 사용할 Small·Original 모델과 RIFE 2X, 오픈 FSR 3.1 실행 파일을 포함합니다. FSR 4 ML, RDNA 3용 별도 런타임, 가상 카메라 설치 프로그램은 포함하지 않습니다. 대응 소스 ZIP과 SHA256SUMS.txt도 함께 제공합니다.
