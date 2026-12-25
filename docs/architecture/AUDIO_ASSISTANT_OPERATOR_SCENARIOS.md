# Audio Asistan: dialog dan tindakan
Penawaran harus spesifik: nama perangkat, aksi, dan hasil yang bisa diperiksa. Satu keputusan per bubble. **Oke/Nanti** untuk rekomendasi siap pakai; langkah manual hanya atas pilihan operator. Jangan melabeli port sebagai mic dari nomor pin atau ketiadaan sinyal.

| Kejadian | Robot mengatakan | Tindakan |
| --- | --- | --- |
| Pertama melihat robot | “Mau ngobrol pakai bahasa apa?” **Bahasa Indonesia / English** | Ingat pilihan khusus robot, bukan mengubah bahasa Windows. Pemulihan rute yang sudah sah tetap berjalan. |
| Baru pertama buka | “Saya menemukan [perangkat]. Mau saya pakai untuk input dan output?” | Oke → apply rute yang cocok; setelah readback sebutkan perangkat dan rute aktual. |
| Output hidup, CH 1 kosong | “Mau saya sambungkan [input] ke CH 1?” | Oke → bind tepat pin yang ditawarkan ke CH 1 melalui jalur hot edit. Nanti → jangan tawarkan ulang pilihan yang sama. Jika tidak ada pin resmi atau rute sudah ada, jangan meminta setup. |
| Ganti perangkat | “Ganti perangkat audio?” | Double-click → Ya → daftar ringkas → apply pilihan; utamakan rekomendasi. Manual membuka pengaturan penuh. |
| Perangkat lepas | “[Perangkat] terlepas. Mau pakai [cadangan] sementara?” | Hanya otomatis untuk cadangan yang sudah diizinkan. Jangan arm mic ke speaker secara otomatis. Jika tidak ada kandidat, tawarkan manual. |
| Perangkat kembali | “Mau kembali ke [perangkat]?” | Kembali otomatis hanya jika diizinkan dan pilihan user masih sama. Rollback ke jalur aktif jika apply gagal. |
| Reopen/pulih | “Perubahan sesi terakhir berhasil dipulihkan.” | Ucapkan hanya setelah restore sukses. Jangan menimpa pilihan perangkat/rute yang masih valid. |
| Mic dan panduan vokal | “Saya sambungkan input mic ke CH 1.” → “Channel 01 sudah saya beri nama dan ikon MIC. Coba bicara sebentar.” → “Yey! Suara mic sudah masuk ke mixer.” | Nama dan ikon mengikuti readback rute yang benar. Sinyal harus datang dari pin yang diterima, dengan meter channel pada revisi yang sama. Jangan menyamakan perangkat tersambung, input lain, noise konstan atau rack lama dengan konfirmasi mic. |
| Level stream stabil di luar target | “Mau saya naikkan/turunkan [x] dB?” | Hanya dari pengukuran STREAM, bukan MAIN; apply halus setelah Oke, cek level/true peak. |
| Belum bunyi | “Fader MAIN di nol” / “Belum ada sinyal masuk, coba bicara.” | Sebutkan penyebab yang diketahui. Jangan mengubah fader, mute atau menaikkan gain tanpa persetujuan. |

Panel mengambang milik mixer, ingat posisi, tidak menutupi MAIN atau menginterupsi audio. Tutup hanya mengubah visibilitas. Bahasa mengikuti locale. Bubble progres dan status selesai mengikuti operasi dan readback, bukan simulasi. Tabel ini adalah kontrak target, bukan bukti semua baris selesai atau lulus tes perangkat.

**Penawaran SoundPad di build FIELD:** “Mau efek suara seru untuk SoundPad?” **[Mau] [Nanti]**.
Setelah Mau, worker membaca dan menyimpan empat WAV yang dipaketkan (Akh,
Faaah, Ketawa, Punch). Empat pad yang masih kosong dan default di halaman
pertama diisi tanpa menimpa pad buatan user. Tidak pernah autoplay; klaim
“siap” hanya setelah penerimaan PCM. Nanti menunda untuk sesi itu. Sumber
dan batas redistribusi ada di `assets/sfx-field/SOURCE-NOTICE.txt`.

### Karaoke: langkah mandiri berdasarkan resep pemilik
Pilihan **Karaoke** adalah persetujuan satu kali untuk menyiapkan FX yang
masih kosong. Rute dan sample rate berasal dari perangkat serta graph
lokal, bukan file proyek referensi. Browser atau Music Player yang sudah
terpasang dipertahankan; SoundPad tidak dipakai sebagai key musik.

- MIC: Anti Noiz, Compressor, AntiVals, Alosis, Vocal Delay, Reverb-Sis,
  de-Ezzer. Stereo line yang sudah ada tidak diubah menjadi mic mono,
  atau dipaksa melalui noise/pitch correction.
- Musik: Auto Ducker (key = ChannelId MIC aktual), 8D-SonKu.
- MAIN: Dynamic EQ bila tersedia di build, de-Ezzer, Enhancer V2, Limiter.

Setiap FX disiapkan dari state portable yang divalidasi oleh factory
pada sample rate/quantum perangkat sekarang, lalu dipasang melalui intent
dan readback graph biasa. AntiVals menerima ChannelId musik lokal bila
jalurnya terverifikasi. Tidak pernah membuka proyek Default.smix,
menyalin ID, pin, hotkey, device atau fader pemilik. FX lama tetap utuh;
jika satu target penuh atau efek tidak kompatibel, lanjutkan efek lain.
Bubble pendek adalah receipt setelah pemasangan sukses, bukan simulasi,
bukan persetujuan tambahan, dan tidak memperlambat callback audio.
Bila mic belum terhubung, siapkan FX yang tersedia tanpa mengaku sinyal masuk.

Panduan manual (opsional setelah pemilihan eksplisit) tetap berbeda:



1. Tawarkan input mono yang diketahui untuk CH 01. Setelah operator setuju dan rute diterima, beri nama **MIC** dan ikon mic. Jangan menimpa nama channel yang sudah disesuaikan.
2. Minta operator bicara. Nyatakan sinyal berhasil hanya setelah pin yang tepat berubah bersama meter channel yang valid. Jika belum ada sinyal, tinggalkan rack apa adanya.
3. Tawarkan **Anti Noiz**, **Kompresor**, **Parametric EQ**, **Reverb-Sis · Live Ballad**, dan **Vocal Delay · Smart Live** satu per satu. Gunakan slot berikutnya, pertahankan posisi dan setelan lama, dan lewati efek yang sudah terpasang. EQ dimulai datar. Tidak ada auto-makeup gain untuk kompresor panduan.
4. Setelah pemasangan Anti Noiz dikonfirmasi, tanyakan lagi apakah robot boleh memilih preset. Gunakan **MIC VOCAL** jika preset lokal ada, unik, dan lolos validasi. Jika tidak ada, gunakan preset pabrik **Vocal / Gentle** dan sebutkan nama yang benar setelah ACK. Jangan menyebut bahwa profil kebisingan baru telah dipelajari.
5. Tombol **Lewati** tidak mengubah efek. Menutup asisten, berpindah perangkat/session, mute/route berubah, atau kehilangan receipt menghentikan atau menunda panduan; tidak ada ulang otomatis. Pesan pemulihan tetap lebih penting daripada tawaran opsional.


## Canonical integration checkpoint
- Native SVG/JUCE work is reconciled in [PR #1049](https://github.com/masarray/arsonmix/pull/1049). Keep one live HEAD, one exact-source owner FIELD artifact, and separate code integration from physical acceptance and public release.
- Language and guided mic routing are descendants of `8731605`. The older automatic rack from `05395df` is historical; the current guided UI no longer auto-inserts it. The opt-in SoundPad pack is a descendant of `c4b88c7`. The PNG thought/chat from [Figma](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW?node-id=1168-62) are used by native narration states. Transparent pixels outside robot/bubble don't claim mixer input. Language, device choices and recovery continue to use their explicit controls.
- Keep older BrowserRuntime branches #1166/#1169 as historical evidence, not overwrite candidates. The tested embedded Browser stays; global site transport is not presented as supported. #1251 changes owned **WebView** FX editors, not the active native UI workstream. #1175 is historical WebView FIELD documentation, not another native delivery candidate. Do not merge those branches wholesale into #1049.
- Keep unresolved work visible: physical verification of the starter workflow, demo/physical ASIO hotplug → authorized WASAPI fallback → preferred ASIO return, and a true post-STREAM LUFS readback before automatic gain advice. Do not infer support from a mockup or cached build. The four test samples remain outside public Setup packaging.

### Paired TWS offline and return (Windows)
If the primary output disappears, preserve mixer and FX intent and hold only
physical output admission. A committed, matching detached workspace remains
editable even while physical rebind is pending. A stale epoch/revision or
uncommitted capture grants neither offline edit permission nor PCM authority.
Bluetooth can become MMDevice ACTIVE without a PnP interface arrival. Both
events feed the existing bounded CONTROL recovery. A temporary Windows
default with callback progress is not the selected device. Reopen only after
the original active endpoint ID (and selected capture ID, if present) is
confirmed, and keep the existing callback/pin/graph proof before MAIN resumes.
Do not pick an alternate speaker, reset MASTER MUTE, or bypass the held-driver
guard. Physical acceptance: play Browser audio through MAIN with an FX rack,
disconnect TWS, edit the detached rack, reconnect the same endpoint, verify
current rack and both meter/output channels, and repeat with MASTER muted and
with an unrelated default output becoming active.

Also test one ACTIVE notification arriving during a device Apply. Recover only
if the original binding is still selected after Apply settles; a newer manual
selection wins. Test playback with the headset mic closed first, then test
with the headset mic intentionally opened. On Windows 11, Bluetooth Classic
can use mono HFP on the same endpoint ID as stereo A2DP; confirm audible L/R
separation, not just endpoint identity or meter activity. See [Microsoft's
Bluetooth Classic audio documentation](https://learn.microsoft.com/en-us/windows-hardware/drivers/bluetooth/bluetooth-classic-audio#selection-of-a2dp-and-hfp-endpoints).
