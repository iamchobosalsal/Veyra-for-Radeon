## Veyra for Radeon 1.0.3

라데온 NR 3단에서 피부와 옷에 넓게 번지는 광택을 줄인 Windows x64용 커뮤니티 프리릴리스입니다. [프로그램 ZIP 다운로드](https://github.com/iamchobosalsal/Veyra-for-Radeon/releases/download/v1.0.3/Veyra-Radeon-1.0.3-AMD-win64-portable.zip) · [한국어 매뉴얼](https://github.com/iamchobosalsal/Veyra-for-Radeon/releases/download/v1.0.3/Veyra-Radeon-Guide.ko.html)

### 화질 변경

- SDR 기본 스타일에서 세 번째 NR 레이어가 이미 밝은 피부나 옷을 한 번 더 밝히는 양을 줄였습니다. 같은 해상도의 첫 두 레이어는 3단에서도 원본을 기준으로 명암을 잡습니다.
- 움직이는 얼굴과 옷감의 결을 보존하도록 프레임 사이의 보정을 조정했습니다. 저장한 NR 설정으로 바로 적용됩니다.
- 로컬 시험판에 있던 화면 간접광 옵션은 뺐습니다. RX 9070 XT에서 같은 4K 입력과 RIFE 2배 설정으로 2단·3단 출력을 비교했습니다. [검증 조건과 결과](https://github.com/iamchobosalsal/Veyra-for-Radeon/blob/v1.0.3/docs/radeon/RELEASE_1.0.3_VALIDATION.md)

### 설치

프로그램 ZIP 전체를 새 폴더에 풀고 맨 위의 **Veyra.exe**를 실행하세요. 이전 설정을 옮기려면 Veyra를 닫고 기존 폴더의 `runtime_local/user-data-2.0.0`을 새 폴더의 같은 위치에 복사하세요. 한국어 매뉴얼은 프로그램 안의 `versions/1.0.3/docs/radeon/Veyra-Radeon-Guide.ko.html`에서도 열 수 있습니다.

개발용 대응 소스와 다운로드 검증용 `SHA256SUMS.txt`를 함께 제공합니다. 이 포크의 기반이 된 프로젝트는 [원본 Veyra](https://github.com/Likely7/Veyra-NRVideo)입니다.
