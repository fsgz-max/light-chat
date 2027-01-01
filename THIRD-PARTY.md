# Чужой код и источники

## danslo/neutrino2-vulkan

<https://github.com/danslo/neutrino2-vulkan> — поддержка Neutrino-2 для llama.cpp. По описанию формата (`FORMAT.md`) и патчам оттуда написан этот движок, а `tests/unpack.cpp` содержит функцию разбора весов из патча: с ней сверяется быстрая. Лицензия MIT:

```
MIT License

Copyright (c) 2026 Daniel Oliveira
Copyright (c) 2023-2026 The ggml authors (llama.cpp, which the patch modifies)

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## OpenCL-Headers

<https://github.com/KhronosGroup/OpenCL-Headers> — заголовки в `engine/opencl/CL`, © The Khronos Group Inc. Лицензия Apache 2.0, полный текст — [engine/opencl/LICENSE](engine/opencl/LICENSE).

## Библиотеки для Gemma

Входят в готовое приложение, в этом репозитории их нет: сборка скачивает их по списку [app/libs.txt](app/libs.txt). Лицензия у всех Apache 2.0, полный текст — [engine/opencl/LICENSE](engine/opencl/LICENSE).

- [LiteRT-LM](https://github.com/google-ai-edge/LiteRT-LM) 0.21.0 и [LiteRT](https://github.com/google-ai-edge/LiteRT) 2.5.0 — © Google. Списки чужого кода, из которого они собраны, лежат внутри приложения: `assets/litertlm-android-notice.txt` и `assets/litert-gpu-notice.txt`.
- [Gson](https://github.com/google/gson) 2.14.0 — © Google.
- [Kotlin](https://github.com/JetBrains/kotlin) 2.4.0 и [kotlinx.coroutines](https://github.com/Kotlin/kotlinx.coroutines) 1.11.0 — © JetBrains и авторы Kotlin.

## Unicode

Таблица видов знаков в `engine/unicode.h` получена из базы данных Unicode 15.0.0. [Условия](https://www.unicode.org/license.txt):

```
UNICODE LICENSE V3

COPYRIGHT AND PERMISSION NOTICE

Copyright © 1991-2026 Unicode, Inc.

NOTICE TO USER: Carefully read the following legal agreement. BY
DOWNLOADING, INSTALLING, COPYING OR OTHERWISE USING DATA FILES, AND/OR
SOFTWARE, YOU UNEQUIVOCALLY ACCEPT, AND AGREE TO BE BOUND BY, ALL OF THE
TERMS AND CONDITIONS OF THIS AGREEMENT. IF YOU DO NOT AGREE, DO NOT
DOWNLOAD, INSTALL, COPY, DISTRIBUTE OR USE THE DATA FILES OR SOFTWARE.

Permission is hereby granted, free of charge, to any person obtaining a
copy of data files and any associated documentation (the "Data Files") or
software and any associated documentation (the "Software") to deal in the
Data Files or Software without restriction, including without limitation
the rights to use, copy, modify, merge, publish, distribute, and/or sell
copies of the Data Files or Software, and to permit persons to whom the
Data Files or Software are furnished to do so, provided that either (a)
this copyright and permission notice appear with all copies of the Data
Files or Software, or (b) this copyright and permission notice appear in
associated Documentation.

THE DATA FILES AND SOFTWARE ARE PROVIDED "AS IS", WITHOUT WARRANTY OF ANY
KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT OF
THIRD PARTY RIGHTS.

IN NO EVENT SHALL THE COPYRIGHT HOLDER OR HOLDERS INCLUDED IN THIS NOTICE
BE LIABLE FOR ANY CLAIM, OR ANY SPECIAL INDIRECT OR CONSEQUENTIAL DAMAGES,
OR ANY DAMAGES WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS,
WHETHER IN AN ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION,
ARISING OUT OF OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THE DATA
FILES OR SOFTWARE.

Except as contained in this notice, the name of a copyright holder shall
not be used in advertising or otherwise to promote the sale, use or other
dealings in these Data Files or Software without prior written
authorization of the copyright holder.
```

## Модели

Neutrino-2 © 2026 Fermion Research, Inc., [Fermion Community License 1.1](https://huggingface.co/paulccg/Neutrino-2-Trellis/blob/main/LICENSE.md). Получена из Inkling-2-Mini от Thinking Machines Lab (Apache 2.0). Файл GGUF подготовил [paulccg](https://huggingface.co/paulccg/Neutrino-2-Trellis). Модель в этот проект не входит и вместе с ним не распространяется.

Gemma 4 E4B и E2B © Google, [Apache 2.0](https://www.apache.org/licenses/LICENSE-2.0). Файлы для LiteRT-LM подготовило [litert-community](https://huggingface.co/litert-community). В проект тоже не входят.
