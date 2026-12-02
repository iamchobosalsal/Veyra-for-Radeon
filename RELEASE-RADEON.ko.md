## Veyra for Radeon 1.0.4

Windows x64용 포터블 프리릴리스입니다. 이번 버전은 Radeon에서 NR을 켰을 때 피부와 차체의 잔얼룩을 줄이고, 고주사율 화면에서 RIFE 2배로 플레이할 때 프레임을 조금 더 일찍 표시하도록 조정했습니다. [프로그램 ZIP 다운로드](https://github.com/iamchobosalsal/Veyra-for-Radeon/releases/download/v1.0.4/Veyra-Radeon-1.0.4-AMD-win64-portable.zip) · [한국어 매뉴얼](https://github.com/iamchobosalsal/Veyra-for-Radeon/releases/download/v1.0.4/Veyra-Radeon-Guide.ko.html)

### 달라진 점

- SDR 다중 레이어 NR에서 평평한 피부와 차체 도장면의 얼룩을 덜 강조합니다. 원본에 보이는 머리카락과 차체 윤곽은 조금 더 또렷하게 표현합니다.
- 움직이는 장면에서 이전 프레임의 세부 무늬가 남는 현상을 줄였습니다.
- 고주사율 화면에서 RIFE 2배를 쓸 때 준비된 프레임의 표시 대기를 줄였습니다. RX 9070 XT·240 Hz에서 같은 4K 녹화 영상을 재생했을 때 원본 프레임이 Veyra에 도착해 표시 요청을 마치기까지 걸린 시간의 중앙값은 47.9 ms에서 47.2 ms로 줄었습니다. 비교 대상은 같은 화질 보정을 적용한 직전 시험판입니다. 실제 스틱 입력부터 모니터에 보일 때까지의 지연은 별도 측정이 필요합니다. [검증 조건과 결과](https://github.com/iamchobosalsal/Veyra-for-Radeon/blob/v1.0.4/docs/radeon/RELEASE_1.0.4_VALIDATION.md)

### 설치

프로그램 ZIP 전체를 새 폴더에 풀고 맨 위의 **Veyra.exe**를 실행하세요. 기존 설정을 옮기려면 Veyra를 닫고 이전 폴더의 `runtime_local/user-data-2.0.0`을 새 폴더의 같은 위치에 복사하세요. 한국어 매뉴얼은 `versions/1.0.4/docs/radeon/Veyra-Radeon-Guide.ko.html`에도 들어 있습니다.

개발용 대응 소스와 파일 검증용 `SHA256SUMS.txt`를 함께 제공합니다. [원본 Veyra 프로젝트](https://github.com/Likely7/Veyra-NRVideo)
