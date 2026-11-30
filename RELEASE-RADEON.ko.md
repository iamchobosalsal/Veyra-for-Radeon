## Veyra for Radeon 1.0.2

Windows x64용 Radeon 커뮤니티 프리릴리스입니다. 프로그램 ZIP 전체를 새 폴더에 풀고 맨 위의 **Veyra.exe**를 실행하세요. [프로그램 ZIP 다운로드](https://github.com/iamchobosalsal/Veyra-for-Radeon/releases/download/v1.0.2/Veyra-Radeon-1.0.2-AMD-win64-portable.zip) · [사진으로 따라 하는 한국어 매뉴얼](https://github.com/iamchobosalsal/Veyra-for-Radeon/releases/download/v1.0.2/Veyra-Radeon-Guide.ko.html)

### 녹화

AMD 내장 그래픽과 외장 그래픽이 같은 이름의 하드웨어 인코더를 제공하면 녹화 시작 시 `MFT type/header negotiation failed`가 뜨는 문제를 수정했습니다. 이제 Veyra가 화면을 처리하는 GPU의 인코더를 먼저 엽니다. RX 9070 XT에서 3840×2160 H.264와 HEVC 테스트 영상을 각각 녹화하고 MP4의 영상과 스테레오 소리를 확인했습니다.

### 색상과 움직임

- 새 설치는 **맑은 햇빛**으로 시작합니다. 색온도 −13, 노란색 채도 −18, 밝은 영역 +8을 적용합니다. 색상 탭에서 바꾸거나 끄면 다음 실행에도 선택이 유지됩니다.
- SDR 두 레이어 NR에서 하늘의 푸른색과 그늘의 밝기를 원본에 가깝게 유지하면서 얼굴의 하이라이트와 주름의 명암을 살렸습니다.
- RIFE 2배 보간에서 움직이는 경계의 위치를 보정해 중간 프레임을 합성합니다.

### 파일

처음 사용하는 분은 위 매뉴얼을 내려받아 브라우저에서 여세요. 압축을 푼 프로그램에서도 `versions/1.0.2/docs/radeon/Veyra-Radeon-Guide.ko.html`을 열 수 있습니다. 기존 사용자는 설정을 옮기려면 Veyra를 닫은 뒤 이전 폴더의 `runtime_local/user-data-2.0.0`을 새 폴더의 같은 위치에 복사하세요.

개발용 대응 소스와 다운로드 검증용 `SHA256SUMS.txt`도 제공합니다. [검증 환경과 결과](https://github.com/iamchobosalsal/Veyra-for-Radeon/blob/v1.0.2/docs/radeon/RELEASE_1.0.2_VALIDATION.md)

원본 [Veyra](https://github.com/Likely7/Veyra-NRVideo)를 기반으로 한 비공식 포크입니다. 원본 프로젝트와 각 구성 요소의 저작권 및 라이선스 고지를 함께 제공합니다.
