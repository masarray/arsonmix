"""Build the Indonesian marketing homepage from the canonical English template.

Only copy and public URLs change. Verified download attributes, image provenance,
IDs, DOM structure and the mixer preview stay untouched.
"""
from pathlib import Path
from html import escape, unescape
import json
import re
import shutil
from public_community import localize_community_home

COPY = json.loads(r'''{
  "Watch the ArSonMix demo": "Tonton demo ArSonMix",
  "Set up audio and hear your first mix.": "Atur perangkat audio dan dengarkan hasilnya.",
  "Windows Native Beta.16 includes Audio Assistant, AntiVals, Enhancer V1/V2, Harmony V2 and Multiband Dynamics.": "Windows Native Beta.16 dilengkapi robot asisten, AntiVals, Enhancer V1/V2, Harmony V2 dan Multiband Dynamics.",
  "Windows gets the newest features. Linux and macOS have earlier previews.": "Windows mendapat fitur terbaru. Linux dan macOS menyediakan versi uji coba sebelumnya.",
  "Speak or play a song. Try a ready-made effect or EQ preset to shape your sound.": "Coba bicara ke mic atau putar lagu. Pilih setelan efek atau equalizer (EQ) yang siap dipakai.",
  "Start at low volume. The robot helps connect your mic and can set up starter effects, including a compressor and limiter, on a new mic channel.": "Mulai dengan volume kecil. Robot bantu sambungkan mic. Buat kanal mic baru, robot juga bisa siapin efek dasar, termasuk kompresor dan limiter.",
  "Follow Audio Assistant": "Minta bantuan robot",
  "Run the Windows installer, then open ArSonMix.": "Buka file yang sudah diunduh, ikuti langkah instalasi, lalu buka ArSonMix.",
  "No extra gear needed. Play through your laptop speakers, or use Bluetooth earbuds, an audio interface, or a sound card.": "Nggak perlu alat tambahan. Pakai speaker laptop, earbud Bluetooth (TWS), audio interface, atau sound card.",
  "From install to first sound": "Cara mulai dalam 3 langkah",
  "WINDOWS QUICK START": "MULAI DI WINDOWS",
  "A little blue robot helps set up your mixer so you can hear your first sound.": "Robot biru bantu atur mixer dan sambungkan jalur suara sampai kamu bisa mulai tes suara.",
  "New to mixing?": "Baru pertama kali pakai mixer?",
  "See how to start": "Lihat cara mulai",
  "Start with a built-in preset. No need to set everything up from scratch.": "Pakai preset, setelan siap pakai. Nggak perlu mulai dari nol.",
  "One free mixer.": "Satu mixer gratis.",
  "Karaoke, vocals and streaming.": "Karaoke, vokal, dan streaming.",
  "ArSonMix — Free and Open-Source Digital Mixer": "ArSonMix — Mixer Digital Gratis dan Open Source",
  "Skip to content": "Lewati ke konten",
  "Effects": "Efek",
  "Workflows": "Alur kerja",
  "Learn": "Belajar",
  "Help": "Bantuan",
  "Community": "Komunitas",
  "Join the community": "Gabung komunitas",
  "Report a problem": "Laporkan masalah",
  "Suggest a feature": "Usulkan fitur",
  "Browse community feedback": "Lihat masukan komunitas",
  "No account needed to download. Sign in to the forum to share feedback.": "Unduh tanpa akun. Masuk ke forum untuk berbagi masukan.",
  "Download": "Unduh",
  "Free and open-source digital mixer": "Mixer digital gratis dan open source",
  "Your live sound.": "Suara live Anda.",
  "Under your control.": "Dalam kendali Anda.",
  "Sing over music, mix your microphone and instruments, or get your sound ready for a livestream. New to mixing? On Windows, a little blue robot called Audio Assistant helps you choose your audio devices.": "Nyanyi dengan musik pengiring, gabungkan suara mikrofon dan instrumen, atau siapkan audio untuk siaran langsung. Baru belajar mixing? Di Windows, robot biru mungil bernama Audio Assistant membantu Anda memilih perangkat audio.",
  "First time? Start here": "Baru pertama kali? Mulai di sini",
  "Download ArSonMix": "Unduh ArSonMix",
  "Try mixer preview": "Coba preview mixer",
  "Free to download · No sign-up required": "Gratis diunduh · Tanpa registrasi",
  "System requirements": "Persyaratan sistem",
  "Mixing console": "Konsol mixer",
  "View full size": "Lihat ukuran penuh",
  "Earlier mixer screenshot": "Tangkapan layar mixer versi sebelumnya",
  "Explore interactive preview": "Jelajahi preview interaktif",
  "MAKE IT YOURS": "SESUAIKAN DENGAN KEBUTUHAN",
  "What do you want to mix?": "Apa yang ingin Anda mix?",
  "Voice + music": "Vokal + musik",
  "Live vocals": "Vokal live",
  "Shape your voice": "Bentuk karakter vokal",
  "Connect your mix": "Hubungkan hasil mix",
  "Guitar": "Gitar",
  "Find your tone": "Temukan karakter suara",
  "01 / INSIDE THE MIXER": "01 / DI DALAM MIXER",
  "One console.": "Satu konsol.",
  "Every signal in view.": "Semua sinyal terlihat.",
  "See your levels, effects and audio connections together in one workspace.": "Lihat level, efek, dan koneksi audio dalam satu ruang kerja.",
  "WIRE & input gain": "WIRE & gain input",
  "Signal flow": "Aliran sinyal",
  "Levels & faders": "Level & fader",
  "Hands-on mixing": "Mixing langsung",
  "Explore the mixer interface in your browser, then create your live mix in the desktop app.": "Jelajahi antarmuka mixer di browser, lalu buat mix live di aplikasi desktop.",
  "02 / YOUR WORKFLOW": "02 / ALUR KERJA ANDA",
  "Make every mix yours.": "Buat mix dengan karakter Anda.",
  "From voice to instruments.": "Dari vokal hingga instrumen.",
  "Balance your sources, shape your sound and enjoy a connected mixing workflow.": "Seimbangkan sumber audio, bentuk karakter suara, dan nikmati alur mixing yang terintegrasi.",
  "Mix your audio": "Mix audio Anda",
  "Balance your microphone, music and instruments. Connect channels visually with WIRE routing.": "Seimbangkan mikrofon, musik, dan instrumen. Hubungkan channel secara visual dengan WIRE routing.",
  "Built-in sound effects": "Efek audio bawaan",
  "Add vocal harmonies, echoes, spacious sound and guitar tones. Shape your mix with EQ and compression, or add compatible VST3 audio plug-ins.": "Tambahkan harmoni vokal, echo, nuansa ruang, dan karakter gitar. Bentuk mix dengan EQ dan kompresi, atau tambahkan plugin audio VST3 yang kompatibel.",
  "Play music alongside your mix, with key and tempo information at hand.": "Putar musik bersama mix Anda, dengan informasi key dan tempo.",
  "Karaoke with YouTube (Windows)": "Karaoke dengan YouTube (Windows)",
  "Play music from YouTube, mix it with your voice and add effects using the built-in browser.": "Putar musik dari YouTube, campur dengan suara kamu, lalu tambahkan efek menggunakan browser bawaan.",
  "03 / BUILT-IN AUDIO EFFECTS": "03 / EFEK AUDIO BAWAAN",
  "Transform your sound.": "Ubah karakter suara Anda.",
  "Explore the sound tools.": "Jelajahi perangkat efek audio.",
  "From rich vocal harmonies to immersive spaces and expressive guitar tones. Explore the tools that make each mix your own.": "Dari harmoni vokal yang kaya hingga nuansa ruang imersif dan karakter gitar yang ekspresif. Temukan efek untuk membentuk mix Anda sendiri.",
  "Eight featured editors. Explore the full native FX and FactoryFX guides for every available effect.": "Delapan editor pilihan. Jelajahi panduan lengkap FX native dan FactoryFX untuk setiap efek yang tersedia.",
  "Explore all FX guides": "Jelajahi semua panduan FX",
  "SPATIAL / HEADPHONES": "SPASIAL / HEADPHONE",
  "Make sound move around you when listening on headphones.": "Buat suara bergerak mengelilingi Anda saat menggunakan headphone.",
  "VOICE / CREATIVE DELAY": "VOKAL / DELAY KREATIF",
  "Add timed echoes to your voice, from subtle repeats to creative vocal throws.": "Tambahkan echo bertempo pada vokal, dari pengulangan halus hingga aksen kreatif.",
  "VOCAL / HARMONY": "VOKAL / HARMONI",
  "Add harmony voices and double your vocals for a fuller sound.": "Tambahkan suara harmoni dan doubling agar vokal lebih penuh.",
  "TONE / FILTERS": "TONE / FILTER",
  "Adjust bass, mids and treble to shape the tone of each channel.": "Atur bass, mid, dan treble untuk membentuk karakter setiap channel.",
  "DYNAMICS / LEVEL": "DINAMIKA / LEVEL",
  "Help keep loud and quiet parts of a performance more balanced.": "Jaga keseimbangan bagian keras dan pelan dari penampilan Anda.",
  "TONE / 31 BANDS": "TONE / 31 BAND",
  "Fine-tune your sound across 31 frequency bands.": "Sesuaikan karakter suara melalui 31 band frekuensi.",
  "Space and guitar tone.": "Nuansa ruang dan karakter gitar.",
  "VENUE / SPACE": "VENUE / RUANG",
  "Give your mix the atmosphere of a concert hall, arena or cinema.": "Hadirkan suasana gedung konser, arena, atau bioskop dalam mix Anda.",
  "GUITAR / AMPLIFIER": "GITAR / AMPLIFIER",
  "Shape your guitar sound with noise gate, overdrive, amp and speaker cabinet controls.": "Bentuk suara gitar dengan kontrol noise gate, overdrive, amplifier, dan speaker cabinet.",
  "Browse all FX user guides": "Lihat semua panduan penggunaan FX",
  "Explore the interactive digital mixer": "Jelajahi mixer digital interaktif",
  "From your first sound": "Dari suara pertama",
  "to a confident mix.": "hingga mahir mixing.",
  "New to digital mixing? Follow visual lessons, try interactive concept labs and build a mix of your own.": "Baru mengenal mixer digital? Ikuti pelajaran visual, coba lab interaktif, dan buat mix Anda sendiri.",
  "Explore Academy": "Jelajahi Academy",
  "Belajar dalam Bahasa Indonesia →": "Learn in English →",
  "Make your first mix": "Coba suara",
  "Connect your audio and hear the result.": "Hubungkan audio dan dengarkan hasilnya.",
  "Understand signal flow": "Pahami aliran sinyal",
  "Learn where sound comes from and goes.": "Pelajari sumber dan tujuan aliran audio.",
  "Connect with WIRE": "Hubungkan dengan WIRE",
  "Route audio with confidence.": "Atur routing audio dengan percaya diri.",
  "Find answers": "Temukan solusi",
  "Solve common audio problems.": "Atasi masalah audio yang umum.",
  "04 / FIRST SOUND": "04 / SUARA PERTAMA",
  "Get started in three steps.": "Mulai dalam tiga langkah.",
  "Have a microphone and headphones or speakers ready. If you only want to play music, you can start without a microphone. These steps are for Windows Native Beta.16.": "Siapkan mikrofon serta headphone atau speaker. Kalau hanya ingin memutar musik, Anda bisa mulai tanpa mikrofon. Langkah ini untuk Windows Native Beta.16.",
  "Follow the full beginner guide": "Baca panduan lengkap pemula",
  "Download and install": "Unduh dan instal",
  "Download the Windows installer below and run Setup.exe. Then open ArSonMix.": "Unduh installer Windows di bawah, jalankan Setup.exe, lalu buka ArSonMix.",
  "Browser Runtime included in Setup": "Browser sudah disertakan dalam installer",
  "Let Audio Assistant help": "Atur perangkat dengan Audio Assistant",
  "Keep the volume low. When the blue robot offers help, review its device suggestion and confirm if it’s the one you want. You can also choose devices in Audio I/O.": "Mulai dengan volume rendah. Saat robot biru menawarkan bantuan, cek perangkat yang disarankan dan konfirmasi jika sesuai. Anda juga bisa memilih perangkat di Audio I/O.",
  "Speak into the microphone or play a song. Raise the volume slowly, try an effect, and save your mix.": "Bicara ke mikrofon atau putar lagu. Naikkan volume perlahan, coba satu efek, lalu simpan setelan Anda.",
  "05 / DOWNLOAD": "05 / UNDUH",
  "Download ArSonMix.": "Unduh ArSonMix.",
  "Windows Beta.18 uses the standard BrowserRuntime. Release scans with Microsoft Defender active reported no detections. The 30-minute synthetic playback check also passed with the microphone path active.": "Beta.18 Windows memakai BrowserRuntime standar. Dipindai dengan Microsoft Defender aktif; tidak ada deteksi dalam pengujian rilis. Uji pemutaran sintetis 30 menit juga lulus dengan jalur mikrofon tetap aktif.",
  "Notice for users of Beta.10 or Beta.11": "Pemberitahuan untuk pengguna Beta.10 atau Beta.11",
  "Notice for users of Beta.10 or Beta.11:": "Pemberitahuan untuk pengguna Beta.10 atau Beta.11:",
  "If you installed Beta.10 or Beta.11, stop using that version. Use the latest version and run a Windows Security scan.": "Jika pernah memasang Beta.10 atau Beta.11, jangan gunakan lagi versi tersebut. Gunakan versi terbaru dan jalankan pemindaian Windows Security.",
  "Beta.10 and Beta.11 are no longer available. Close the older app, allow quarantine, and do not add antivirus exclusions.": "Beta.10 dan Beta.11 tidak lagi tersedia. Tutup aplikasi versi lama, biarkan Windows Security mengarantina file yang terdeteksi, dan jangan tambahkan pengecualian antivirus.",
  "Microsoft’s Windows Security scan guide": "Panduan pemindaian Windows Security dari Microsoft",
  "Get ArSonMix for your computer. Free, open source and ready to download. Windows early access brings you the latest mixer and effects.": "Dapatkan ArSonMix untuk komputer Anda. Gratis, open source, dan siap diunduh. Windows early access menghadirkan mixer dan efek terbaru.",
  "Windows is the primary platform. Earlier Linux and macOS releases are listed alongside it.": "Windows merupakan platform utama. Rilis Linux dan macOS sebelumnya juga tersedia di daftar ini.",
  "Checking downloads…": "Mengecek unduhan…",
  "CHECKING": "MEMERIKSA",
  "SECURITY HOLD": "DITAHAN SEMENTARA",
  "Download paused": "Unduhan ditahan",
  "Security review in progress. Older Windows downloads are not offered during this review.": "Pemeriksaan keamanan sedang berlangsung. Unduhan Windows versi lama tidak ditawarkan selama pemeriksaan ini.",
  "Windows 10/11 · 64-bit · Main release platform": "Windows 10/11 · 64-bit · Platform rilis utama",
  "Checking package…": "Memeriksa paket…",
  "Checking download…": "Mengecek unduhan…",
  "Apple Silicon and Intel": "Apple Silicon dan Intel",
  "System requirements — Windows": "Persyaratan sistem — Windows",
  "Hardware and software requirements for the Windows edition.": "Persyaratan perangkat keras dan perangkat lunak untuk edisi Windows.",
  "Download size is shown on the Windows download card. Allow extra space for installation.": "Ukuran unduhan ditampilkan pada bagian unduh Windows. Siapkan ruang tambahan untuk instalasi.",
  "Component": "Komponen",
  "Minimum (estimated)": "Minimum (perkiraan)",
  "Recommended": "Rekomendasi",
  "Intel or AMD 64-bit dual-core processor": "Prosesor Intel atau AMD 64-bit dual-core",
  "Intel or AMD 64-bit quad-core processor or better": "Prosesor Intel atau AMD 64-bit quad-core atau lebih baik",
  "8 GB or more": "8 GB atau lebih",
  "Storage": "Penyimpanan",
  "HDD or SSD": "HDD atau SSD",
  "Graphics": "Grafis",
  "Integrated graphics": "Grafis terintegrasi",
  "Display": "Layar",
  "1920 × 1080 or higher": "1920 × 1080 atau lebih tinggi",
  "Operating system": "Sistem operasi",
  "Audio driver": "Driver audio",
  "Compatible WASAPI or ASIO": "WASAPI atau ASIO kompatibel",
  "Native ASIO driver preferred": "Driver ASIO native disarankan",
  "Minimum: basic mixing and karaoke. More channels, effects and streaming may need more CPU and RAM.": "Minimum: mixing dasar dan karaoke. Lebih banyak channel, efek, serta streaming mungkin membutuhkan CPU dan RAM lebih besar.",
  "Sample rate and buffer size are configurable in Audio Setup according to the audio device and driver. WASAPI works with compatible Windows sound devices; ASIO is commonly used with audio interfaces.": "Sample rate dan buffer size dapat diatur melalui Audio Setup sesuai perangkat dan driver audio. WASAPI mendukung perangkat audio Windows yang kompatibel; ASIO umum digunakan pada audio interface.",
  "downloaded": "kali diunduh",
  "Official downloads from ArSonMix": "Unduhan resmi ArSonMix",
  "Compatibility and advanced downloads": "Kompatibilitas dan unduhan lanjutan",
  "Use a compatible audio device and driver. Native Windows Beta.18 uses the bundled BrowserRuntime, not Microsoft Edge WebView2. Older WebView releases have separate requirements. Windows Setup includes the official": "Gunakan perangkat dan driver audio yang kompatibel. Native Windows Beta.18 menggunakan BrowserRuntime bawaan, bukan Microsoft Edge WebView2. Versi WebView lama memiliki persyaratan tersendiri. Windows Setup menyertakan paket resmi",
  "Standard package as an optional driver. To install it, open Start Menu → ArSonMix Support → Install optional VB-CABLE. Administrator approval and a restart may be needed. Portable does not include or install the driver. VB-CABLE has": "Standard sebagai driver opsional. Untuk memasangnya, buka Start Menu → ArSonMix Support → Install optional VB-CABLE. Persetujuan administrator dan restart mungkin diperlukan. Portable tidak menyertakan atau memasang driver. VB-CABLE memiliki",
  "separate licensing terms": "ketentuan lisensi tersendiri",
  ". For updates, keep a backup of saved mixes. See the": ". Sebelum memperbarui aplikasi, cadangkan mix yang telah disimpan. Lihat",
  "official release notes, portable packages and checksums": "catatan rilis resmi, paket portabel, dan checksum",
  "for release status, supported features, bundled plug-ins and previous versions.": "untuk status rilis, fitur yang didukung, plugin bawaan, dan versi sebelumnya.",
  "06 / BUILD WITH US": "06 / KEMBANGKAN BERSAMA",
  "Your setup. Your feedback.": "Setup Anda. Masukan Anda.",
  "A better ArSonMix.": "ArSonMix yang lebih baik.",
  "Your ideas help shape the next version. Tell us what you love, what you'd like to see and how ArSonMix fits your workflow.": "Ide Anda membantu membentuk versi berikutnya. Ceritakan fitur favorit, kebutuhan, dan penggunaan ArSonMix dalam alur kerja Anda.",
  "No account needed to download. You’ll only need to sign in to send feedback.": "Unduh tanpa akun. Masuk hanya kalau mau kirim masukan.",
  "Get help / report a problem": "Dapatkan bantuan / laporkan masalah",
  "Suggest an improvement": "Usulkan peningkatan",
  "Browse existing feedback": "Lihat masukan lainnya",
  "Create the sound you want.": "Ciptakan suara yang Anda inginkan.",
  "Your next mix starts here. Download ArSonMix and make it your own.": "Mix Anda berikutnya dimulai di sini. Unduh ArSonMix dan sesuaikan dengan kebutuhan Anda.",
  "Explore mixer": "Jelajahi mixer",
  "ARSONMIX / INSIDE THE MIXER": "ARSONMIX / DI DALAM MIXER",
  "Open original ↗": "Buka gambar asli ↗",
  "Independent live audio studio project · © 2026": "Proyek studio audio live independen · © 2026",
  "Mixer preview": "Preview mixer",
  "Built-in FX": "FX bawaan",
  "Feedback": "Masukan",
  "Downloads": "Unduhan",
  "AGPL-3.0 license": "Lisensi AGPL-3.0",
  "ArSonMix is a free, open-source digital mixer for live vocals, karaoke and streaming, with visual WIRE routing, VST3 hosting and built-in vocal effects.": "ArSonMix adalah mixer digital gratis dan open source untuk vokal live, karaoke, dan streaming, dengan routing visual WIRE, hosting VST3, dan efek vokal bawaan.",
  "Live digital mixing, visual WIRE routing and built-in vocal, spatial and guitar effects. Explore the mixer and download ArSonMix for free.": "Mixing digital live, WIRE routing visual, serta efek vokal, spasial, dan gitar bawaan. Jelajahi mixer dan unduh ArSonMix secara gratis.",
  "Real ArSonMix Windows digital mixer with ten colored channel strips, WIRE patch cables, FX rack and tactile faders": "Mixer digital ArSonMix Windows asli dengan sepuluh channel berwarna, kabel WIRE, FX rack, dan fader.",
  "ArSonMix, home": "ArSonMix, beranda",
  "Main navigation": "Navigasi utama",
  "ArSonMix official app icon: MUTE, SOLO and PFL, stereo meters and silver fader": "Ikon resmi ArSonMix: MUTE, SOLO, PFL, meter stereo, dan fader perak",
  "Download ArSonMix for your computer": "Unduh ArSonMix untuk komputer Anda",
  "Open full mixer screenshot": "Buka tangkapan layar mixer penuh",
  "ArSonMix Windows digital mixer showing channel strips, FX racks, wiring patch points, level meters and silver faders": "Mixer ArSonMix Windows dengan channel strip, FX rack, titik koneksi WIRE, meter level, dan fader perak",
  "Choose your audio workflow": "Pilih alur kerja audio Anda",
  "Open detailed WIRE routing screenshot": "Buka tangkapan layar detail WIRE routing",
  "ArSonMix WIRE routing and input gain close-up with colorful patch cables and seven channel knobs": "Detail WIRE routing dan gain input ArSonMix dengan kabel berwarna dan tujuh knob channel",
  "Open detailed faders and meters screenshot": "Buka tangkapan layar detail fader dan meter",
  "Close-up of ArSonMix stereo meters, level readouts and tactile silver mixer faders": "Detail meter stereo, bacaan level, dan fader perak ArSonMix",
  "Built-in FX editor screenshots": "Tangkapan layar editor FX bawaan",
  "View full 8D-SonKu editor screenshot": "Lihat editor 8D-SonKu lengkap",
  "8D-SonKu native WebView editor with binaural map and orbit controls": "Editor WebView native 8D-SonKu dengan peta binaural dan kontrol orbit",
  "View full Vocal Delay editor screenshot": "Lihat editor Vocal Delay lengkap",
  "Vocal Delay V2 Singer editor with time, repeats, echo level and tempo controls": "Editor Singer Vocal Delay V2 dengan kontrol time, repeats, echo level, dan tempo",
  "View full Harmonice editor screenshot": "Lihat editor Harmonice lengkap",
  "Harmonice native editor with four knobs and musical key wheel": "Editor native Harmonice dengan empat knob dan roda key musik",
  "View full Parametric EQ editor screenshot": "Lihat editor Parametric EQ lengkap",
  "Parametric EQ editor showing filter settings and frequency response": "Editor Parametric EQ dengan pengaturan filter dan respons frekuensi",
  "View full Compressor editor screenshot": "Lihat editor Compressor lengkap",
  "Compressor editor showing transfer curve and control knobs": "Editor Compressor dengan kurva transfer dan knob kontrol",
  "View full Graphic EQ 31 editor screenshot": "Lihat editor Graphic EQ 31 lengkap",
  "Graphic EQ 31 with silver hardware chassis and thirty-one labeled faders": "Graphic EQ 31 dengan chassis perak dan 31 fader berlabel",
  "Two newer native Windows FX editor screenshots": "Dua tangkapan layar editor FX native Windows",
  "Explore ImmerSIB details and its six native scene captures": "Jelajahi detail ImmerSIB dan enam capture scene native",
  "ImmerSIB Windows native editor showing Concert Front Row XL venue and spatial controls": "Editor native Windows ImmerSIB dengan venue Concert Front Row XL dan kontrol spasial",
  "Explore Guitar FX Rig and its Windows amplifier editor": "Jelajahi Guitar FX Rig dan editor amplifier Windows",
  "Guitar FX Rig Windows native amplifier editor, Clean Studio; DSP OFFLINE appears in the screenshot": "Editor amplifier native Windows Guitar FX Rig, Clean Studio; DSP OFFLINE terlihat pada gambar",
  "Suggested learning path": "Jalur belajar yang disarankan",
  "Windows logo": "Logo Windows",
  "Linux penguin icon": "Ikon penguin Linux",
  "macOS Apple icon": "Ikon Apple macOS",
  "Close screenshot viewer": "Tutup penampil gambar",
  "Previous screenshot": "Gambar sebelumnya",
  "Next screenshot": "Gambar berikutnya",
  "Windows Native Beta.16 ships with 23 built-in effects, including Harmony V2 and Multiband Dynamics, and an Audio Assistant that can offer to switch back to a preferred device when it returns.": "Windows Native Beta.16 hadir dengan 23 efek bawaan, termasuk Harmony V2 dan Multiband Dynamics, serta Audio Assistant yang bisa menawarkan kembali perangkat pilihan ketika terdeteksi.",
  "FREE DOWNLOAD": "UNDUH GRATIS",
  "AVAILABLE": "TERSEDIA",
  "Download installer ZIP": "Unduh installer ZIP",
  "Download Windows installer": "Unduh installer Windows",
  "Download for Linux": "Unduh untuk Linux",
  "Download for macOS": "Unduh untuk macOS",
  "COMING SOON": "SEGERA HADIR",
  "Not available yet": "Belum tersedia",
  "No verified native package has been published yet.": "Belum ada paket native terverifikasi yang diterbitkan.",
  "Downloads are being prepared. Explore the mixer in your browser.": "Unduhan sedang disiapkan. Jelajahi mixer melalui browser Anda.",
  "Downloads are temporarily unavailable. Please try again.": "Unduhan sementara tidak tersedia. Silakan coba kembali.",
  "Ready to download · ": "Siap diunduh · ",
  " · Alpha preview": " · Preview alpha",
  " · Extract ZIP, run Setup": " · Ekstrak ZIP, jalankan Setup",
  "Download verified ": "Unduh paket terverifikasi ",
  "WIRE routing & input gain": "WIRE routing & gain input",
  "See your channels, routing, effects and faders together.": "Lihat channel, routing, efek, dan fader dalam satu tampilan.",
  "Trace the visual connections from source to destination.": "Ikuti koneksi visual dari sumber hingga tujuan.",
  "Inspect the tactile faders, level readouts and stereo meters.": "Periksa fader, bacaan level, dan meter stereo."
}''')

COPY.update({
  "ArSonMix is a free, open-source digital mixer with a Windows beta and macOS and Linux previews. Mix karaoke, vocals and streams with visual WIRE routing, VST3 and built-in effects. ArSonPlay is the Android companion.": "ArSonMix adalah mixer digital gratis dan open source untuk Windows, dengan versi pratinjau macOS dan Linux. Atur karaoke, vokal dan streaming dengan WIRE, VST3 dan efek bawaan. ArSonPlay adalah mixer pendamping untuk Android.",
  "ArSonMix on desktop and Android": "ArSonMix di komputer dan Android",
  "Windows · Public beta": "Windows · Beta publik",
  "macOS · Preview": "macOS · Pratinjau",
  "Linux · Preview": "Linux · Pratinjau",
  "Android · ArSonPlay": "Android · ArSonPlay",
  "Video tutorials": "Video tutorial",
  "Linux and macOS are native mixer previews. The built-in Browser and some Windows features are not available in these previews.": "Linux dan macOS tersedia sebagai versi uji mixer native. Browser bawaan dan beberapa fitur Windows belum tersedia di versi ini.",
  "Beta.18 is available for Windows, Linux and macOS from the same source. On Linux, extract and open ArSonMix. On macOS 13.3+, drag the app from the DMG into Applications. Apple notarization is pending; macOS may prevent opening the preview.": "Beta.18 tersedia untuk Windows, Linux dan macOS dari sumber kode yang sama. Di Linux, ekstrak lalu buka ArSonMix. Di macOS 13.3+, tarik aplikasi dari DMG ke Applications. Notarisasi Apple belum tersedia; macOS mungkin menolak membuka versi uji ini.",
  " · Native preview · Ubuntu 24.04 · Extract and open": " · Versi uji · Ubuntu 24.04 · Ekstrak lalu buka",
  " · Native preview · macOS 13.3+ target · Not notarized": " · Versi uji · Target macOS 13.3+ · Belum dinotarisi Apple",
  "Beta.18: improved plug-in discovery, saving and restoring mixer settings, and more resilient Browser playback on Windows.": "Beta.18: penemuan plugin dan pemulihan setelan mixer lebih andal, serta pemutaran Browser di Windows lebih tahan gangguan.",
  "Android 9+ · Test version": "Android 9+ · Versi uji",
  "ArSonPlay: mix on your phone": "ArSonPlay: mixing langsung di HP",
  "Mix from your phone with its mic or a compatible USB sound card. Adjust the sound on the touchscreen, or play music in the built-in player.": "Mix langsung di HP pakai mikrofon bawaan atau sound card USB yang cocok. Atur suara lewat layar sentuh, atau putar musik di pemutar bawaan.",
  "Watch the Android walkthrough": "Tonton panduan Android",
  "Try the Android preview": "Cara coba versi Android",
  "No public Android release yet. Follow the guide to try the test version.": "Belum ada rilis publik. Kalau mau coba, ikuti panduan versi uji.",
  "Linux x86-64 · Preview": "Linux x86-64 · Versi uji",
  "Apple Silicon and Intel · Preview": "Apple Silicon dan Intel · Versi uji"
})

def translated(value, extra=None):
    raw = unescape(value)
    if extra and raw in extra:
        return extra[raw]
    if raw in COPY:
        return COPY[raw]
    if raw.startswith("Ready to download · "):
        return raw.replace("Ready to download · ", COPY["Ready to download · "], 1)
    if raw.startswith("Download verified "):
        return raw.replace("Download verified ", COPY["Download verified "], 1)
    if re.match(r"^v\d+\.\d+\.\d+", raw):
        for key in (" · Alpha preview", " · Extract ZIP, run Setup",
                    " · Native preview · Ubuntu 24.04 · Extract and open",
                    " · Native preview · macOS 13.3+ target · Not notarized"):
            raw = raw.replace(key, COPY[key])
        return raw
    return None

def localize_copy(html, extra=None):
    def text_node(m):
        value = m.group()
        clean = value.strip()
        result = translated(clean, extra)
        return value if result is None else value[:len(value)-len(value.lstrip())] + escape(result, quote=False) + value[len(value.rstrip()):]
    def attribute(m):
        result = translated(m.group(2), extra)
        return m.group() if result is None else m.group(1) + '="' + escape(result, quote=True) + '"'
    html = re.sub(r'(?<=>)[^<>]+(?=<)', text_node, html)
    return re.sub(r'\b(alt|aria-label|content)="([^"]*)"', attribute, html)

def publish_home_locale(destination):
    root = Path(destination)
    home = root / "index.html"
    html = home.read_text(encoding="utf-8")
    base = re.search(r'<link rel="canonical" href="([^"]+)">', html).group(1)
    # Rebuild after static release hydration as well; never generate from a
    # previously translated template.
    html = re.sub(r'\s*<!-- locale-links -->.*?<!-- /locale-links -->', '', html, flags=re.S)
    html = re.sub(r'<a class="locale-switch"[^>]*>[^<]*</a>', '', html)
    links = ('<!-- locale-links -->\n'
             '<link rel="alternate" hreflang="en" href="'+base+'">\n'
             '<link rel="alternate" hreflang="id" href="'+base+'id/">\n'
             '<script defer src="./locale.js"></script>\n<!-- /locale-links -->')
    html = html.replace("</head>", links+"\n</head>", 1)
    html = html.replace('<a class="header-cta"', '<a class="locale-switch" href="./id/?lang=id" lang="id" aria-label="Bahasa Indonesia">ID</a><a class="header-cta"', 1)
    home.write_text(html, encoding="utf-8")
    localized = localize_copy(html).replace('<html lang="en">','<html lang="id">',1).replace('content="en_US"','content="id_ID"',1)
    # Keep the machine-readable UTC instant, but show Indonesian users WIB.
    from build_release_catalog import format_release_date
    localized = re.sub(r'(<time class="os-release-date" data-release-date datetime="([^"]+)">)[^<]*(</time>)',
                       lambda m: m[1] + format_release_date(m[2], indonesia=True) + m[3], localized)
    localized = localized.replace('href="./id/?lang=id" lang="id" aria-label="Bahasa Indonesia">ID','href="../?lang=en" lang="en" aria-label="English">EN')
    localized = localized.replace('href="./id/learn/" lang="id"', 'href="../learn/" lang="en"')
    localized = localized.replace('href="./id/learn/"', 'href="../learn/"')
    # Local navigation remains in /id/. Shared media, scripts and preview
    # remain at the root. Prefix all occurrences in srcset too.
    localized = re.sub(r'(?<![\w./])\./(?=(?:media/|fonts/|preview/|favicon|apple-touch-icon|site\.webmanifest|[\w.-]+\.(?:css|js|png|txt)))', '../', localized)
    localized = re.sub(r'(<strong data-download-count>)([0-9,]+)(</strong>)',
                       lambda m: m[1] + m[2].replace(",", ".") + m[3], localized)
    localized = localized.replace('<link rel="canonical" href="'+base+'">','<link rel="canonical" href="'+base+'id/">',1)
    localized = localized.replace('<meta property="og:url" content="'+base+'">','<meta property="og:url" content="'+base+'id/">',1)
    def metadata(m):
        value = json.loads(m.group(2))
        value["url"] = base+"id/"
        value["inLanguage"] = "id"
        value["description"] = COPY.get(value["description"],value["description"])
        return m.group(1)+json.dumps(value,ensure_ascii=False).replace("<","\\u003c")+m.group(3)
    localized = re.sub(r'(<script type="application/ld\+json">)(.*?)(</script>)',metadata,localized,flags=re.S)
    localized = localize_community_home(localized, root)
    (root/"id").mkdir(exist_ok=True)
    (root/"id/index.html").write_text(localized,encoding="utf-8")
    shutil.copyfile(Path(__file__).resolve().parents[1]/"site/locale.js",root/"locale.js")
