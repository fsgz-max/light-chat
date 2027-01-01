---
permalink: /privacy
---

# Политика конфиденциальности приложения «Лёгкий чат»

[English version below](#privacy-policy-for-лёгкий-чат-light-chat)

Действует с 1 января 2027 года. Относится к приложению для Android «Лёгкий чат» (`io.github.fsgzmax.lightchat`). Разработчик — fsgz-max.

**Коротко.** Нейросеть работает прямо в телефоне. Ваши вопросы и её ответы остаются на нём. Разработчик получает только жалобу на ответ, и только если вы сами её отправили. Рекламы, счётчиков посещений и учётных записей в приложении нет. Сторонние библиотеки в нём только те, что нужны для работы модели Gemma, и в интернет они не выходят.

## Что остаётся в телефоне

Разговоры, приложенные к ним фото, записи голоса и файлы, размышления модели, ваши указания ей, журнал её действий и настройки. Они лежат в закрытой папке приложения: другие программы их не видят, и в резервную копию Google они не попадают.

Удалить их можно в любой момент:

- один разговор — подержите его в списке и выберите «Удалить»: вместе с ним удалятся и приложенные файлы;
- все сразу — «Настройки», затем «Удалить все»;
- журнал действий — откройте его в настройках и очистите: вместе с разговорами он не удаляется;
- всё, что лежит в закрытой папке, — удалите само приложение.

**Заметки** хранятся отдельно, обычными текстовыми файлами в папке «Документы/Лёгкий чат». Их могут прочитать программы, которым вы дали доступ к файлам, и после удаления приложения они остаются. Удалить их можно в любом файловом менеджере.

Если вы сохраняете разговоры в файл или нажимаете «Поделиться», текст попадает туда, куда вы его направили. Дальше за него отвечает выбранная вами программа.

## Действия на телефоне

В режиме «Агент» модель может попросить поставить будильник или таймер, открыть приложение, подготовить событие в календаре или записать заметку. Каждое такое действие выполняется, только если вы нажали «Разрешить». Заметки, которые она сама записала, модель читает без вопроса.

- Время и подпись будильника получает ваше приложение «Часы», название и время события — ваш календарь. Дальше за них отвечают эти программы.
- Чтобы открыть приложение по названию, «Лёгкий чат» смотрит, какие приложения установлены. Этот список он не хранит и никуда не передаёт.

## Фото, голос и чтение вслух

- **Фото и файлы** приложение получает, только когда вы сами их выбрали или сняли. Оно сохраняет себе копию, а оригинал не трогает. Снимает ваше приложение «Камера».
- **Микрофон** включается, только когда вы нажали на него или выбрали «Записать голос». Запись остаётся в разговоре, разбирает её модель в телефоне.
- **Диктовку** распознаёт сам телефон, без интернета. Звук при этом не сохраняется. Если нужного языка нет, телефон может скачать его сам.
- **Вслух** читает синтезатор речи, установленный в телефоне. Голосами, которым нужен интернет, приложение не пользуется.

## Википедия

Если вы подключили файл Википедии, модель ищет в нём прямо на телефоне: запросы никуда не отправляются. Приложение открывает только те файлы, которые вы выбрали сами, и ничего в них не меняет. Что модель искала и что нашла, хранится вместе с разговором и удаляется вместе с ним.

## Когда приложение выходит в интернет

**Скачать модель.** По вашей кнопке, один раз для каждой модели, с сайта Hugging Face. Сайт при этом видит то же, что и при любом скачивании: IP-адрес и технические сведения о запросе. Ни разговоров, ни сведений о вас приложение ему не передаёт. [Политика Hugging Face](https://huggingface.co/privacy).

**Отправить жалобу на ответ.** Только когда вы нажали «Отправить» в окне «Пожаловаться на ответ». Уходит вот что:

- причина, которую вы выбрали;
- ваше пояснение, если вы его написали;
- ответ модели, на который вы жалуетесь;
- ваш вопрос, если вы поставили галочку «Приложить мой вопрос»;
- версия приложения.

Имени, почты, номера телефона, модели устройства, его идентификаторов и остального разговора в жалобе нет. Пожалуйста, не пишите личных сведений в пояснении.

По ссылкам в приложении — на лицензию модели, исходный код и эту страницу — открывается ваш браузер.

## Что происходит с жалобами

- **Зачем они нужны.** Чтобы находить и предупреждать вредные ответы модели. Для рекламы и для изучения пользователей жалобы не используются.
- **Кто их видит.** Разработчик приложения. Собирает и хранит жалобы служба Google Forms, поэтому Google обрабатывает их по поручению разработчика и видит IP-адрес отправителя; разработчику этот адрес не показывается. [Политика Google](https://policies.google.com/privacy). Больше никому жалобы не передаются и не продаются.
- **Как они защищены.** Передаются по зашифрованному соединению.
- **Сколько хранятся.** Не дольше 90 дней, потом удаляются.
- **Как удалить раньше.** Напишите разработчику, когда примерно вы отправили жалобу и о каком ответе. Имени в жалобе нет, поэтому иначе её не найти.

Основание для обработки — ваше согласие: жалоба уходит, только когда вы сами нажимаете «Отправить».

## Разрешения

- **Интернет и состояние сети** — для двух случаев выше и чтобы не качать модель через платную сеть без спроса.
- **Работа в фоне** — чтобы дописать ответ, если вы перешли в другое приложение. Как только ответ готов, она прекращается.
- **Будильники** — поставить будильник или таймер, который вы разрешили.
- **Уведомления** — позвать вас, если модель ждёт разрешения, а приложение свёрнуто.
- **Микрофон** — записать голос или продиктовать вопрос. Телефон спросит вас при первом нажатии; без этого разрешения остальное работает.

К камере, контактам, местоположению, содержимому календаря и чужим файлам приложение доступа не просит.

## Дети

Приложение рассчитано на взрослых, от 18 лет. Разработчик не собирает сведения о детях намеренно. Если вы думаете, что они попали в жалобу, напишите, и она будет удалена.

## Изменения

Если политика изменится, новый текст появится на этой странице с новой датой. Прежние версии видны в [истории файла](https://github.com/fsgz-max/light-chat/commits/main/docs/privacy.md).

## Как связаться

Напишите на почту, указанную на странице приложения в Google Play, или оставьте сообщение [на GitHub](https://github.com/fsgz-max/light-chat/issues). Сообщения на GitHub видны всем, поэтому личного там не пишите.

---

# Privacy Policy for «Лёгкий чат» (Light Chat)

Effective January 1, 2027. This policy covers the Android app «Лёгкий чат» (Light Chat, `io.github.fsgzmax.lightchat`), developed by fsgz-max.

**In short.** The AI model runs on your phone. Your questions and its answers stay there. The developer receives only a report about an answer, and only if you choose to send one. The app has no ads, no analytics and no accounts. The only third-party libraries in it are those that run the Gemma model, and they do not use the internet.

## What stays on your phone

Your conversations, the photos, voice recordings and files attached to them, the model's reasoning, your instructions to it, the log of its actions and your settings. They are kept in the app's private storage: other apps cannot see them, and they are not included in Google backups.

You can delete them at any time:

- one conversation: press and hold it in the list and choose «Удалить» (Delete); files attached to it are deleted too;
- all conversations: «Настройки» (Settings), then «Удалить все» (Delete all);
- the action log: open it in Settings and clear it; it is not deleted together with conversations;
- everything in the private storage: uninstall the app.

**Notes** are kept separately, as plain text files in the «Documents/Лёгкий чат» folder. Apps you have given access to your files can read them, and they remain after you uninstall the app. You can delete them in any file manager.

If you save conversations to a file or use «Поделиться» (Share), the text goes where you send it, and the app you chose is responsible for it from then on.

## Actions on your phone

In «Агент» (Agent) mode the model can ask to set an alarm or a timer, open an app, prepare a calendar event or write a note. Each of these is done only if you tap «Разрешить» (Allow). The model reads notes it wrote itself without asking.

- Your clock app receives the time and label of an alarm, and your calendar app receives the title and time of an event. Those apps are responsible for them from then on.
- To open an app by name, Light Chat looks at which apps are installed. It does not store this list or send it anywhere.

## Photos, voice and reading aloud

- **Photos and files** reach the app only when you pick or take them yourself. It keeps its own copy and does not touch the original. Pictures are taken by your camera app.
- **The microphone** is used only after you tap it or choose «Записать голос» (Record voice). The recording stays in the conversation and is processed by the model on the phone.
- **Dictation** is recognised by the phone itself, without the internet, and the sound is not saved. If a language is missing, the phone may download it.
- **Reading aloud** uses the speech engine installed on your phone. The app does not use voices that need the internet.

## Wikipedia

If you connect a Wikipedia file, the model searches it on the phone itself, and the queries are not sent anywhere. The app opens only the files you picked and never changes them. What the model searched for and what it found is kept with the conversation and deleted together with it.

## When the app uses the internet

**To download a model.** Once for each model, when you tap the button, from Hugging Face. The site sees what it sees with any download: your IP address and technical details of the request. The app sends it no conversations and no information about you. [Hugging Face privacy policy](https://huggingface.co/privacy).

**To send a report about an answer.** Only when you tap «Отправить» (Send) in the «Пожаловаться на ответ» (Report this answer) window. The report contains:

- the reason you selected;
- your comment, if you wrote one;
- the model's answer you are reporting;
- your question, if you ticked «Приложить мой вопрос» (Attach my question);
- the app version.

It does not contain your name, email address, phone number, device model, device identifiers or the rest of the conversation. Please do not put personal information in the comment.

Links in the app (to the model license, the source code and this page) open in your browser.

## What happens to reports

- **Purpose.** To find and prevent harmful answers. Reports are not used for advertising or profiling.
- **Who sees them.** The app's developer. Reports are collected and stored with Google Forms, so Google processes them on the developer's behalf and sees the sender's IP address; the developer is not shown that address. [Google privacy policy](https://policies.google.com/privacy). Reports are not sold or shared with anyone else.
- **Security.** Reports are sent over an encrypted connection.
- **Retention.** No longer than 90 days, after which they are deleted.
- **Earlier deletion.** Tell the developer roughly when you sent the report and which answer it was about. Reports carry no name, so there is no other way to find yours.

The legal basis is your consent: a report is sent only when you tap «Отправить» (Send) yourself.

## Permissions

- **Internet and network state**: for the two cases above, and to avoid downloading the model over a metered network without asking.
- **Foreground service**: to finish writing an answer after you switch to another app. It stops as soon as the answer is ready.
- **Alarms**: to set an alarm or a timer that you allowed.
- **Notifications**: to call you when the model is waiting for your permission and the app is minimised.
- **Microphone**: to record your voice or dictate a question. The phone asks you the first time; everything else works without it.

The app does not ask for access to your camera, contacts, location, calendar contents or other apps' files.

## Children

The app is intended for adults aged 18 and over. The developer does not knowingly collect information about children. If you believe a report contains such information, get in touch and it will be deleted.

## Changes

If this policy changes, the new text will appear on this page with a new date. Earlier versions are in the [file history](https://github.com/fsgz-max/light-chat/commits/main/docs/privacy.md).

## Contact

Write to the email address shown on the app's Google Play page, or open an issue [on GitHub](https://github.com/fsgz-max/light-chat/issues). GitHub issues are public, so please do not include personal information there.
