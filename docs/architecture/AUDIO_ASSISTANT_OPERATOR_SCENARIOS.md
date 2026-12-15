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
| Mic yang dipasang robot siap | “Saya sambungkan input mic ke CH 1.” → “Saya siapkan suara siaran yang jelas.” → “Setelan siaran siap. Coba bicara ke mic.” | Setelah readback persis sesuai rute dan rack CH 1 benar-benar kosong, siapkan Anti Noize, compressor, Enhancer ringan, serta peak limiter otomatis tanpa konfirmasi kedua. Default suara kering. Sorot channel/rack yang terlihat tanpa mengubah seleksi. Jangan timpa sesi/rack yang sudah diatur. MIC baru ditetapkan setelah rack diterima. Mode Nyanyi dengan Alosis tetap opsi eksplisit pada setup yang tidak dipandu robot. Ini bukan pengaturan loudness seluruh stream. |
| Level stream stabil di luar target | “Mau saya naikkan/turunkan [x] dB?” | Hanya dari pengukuran STREAM, bukan MAIN; apply halus setelah Oke, cek level/true peak. |
| Belum bunyi | “Fader MAIN di nol” / “Belum ada sinyal masuk, coba bicara.” | Sebutkan penyebab yang diketahui. Jangan mengubah fader, mute atau menaikkan gain tanpa persetujuan. |

Panel mengambang milik mixer, ingat posisi, tidak menutupi MAIN atau menginterupsi audio. Tutup hanya mengubah visibilitas. Bahasa mengikuti locale. Bubble progres dan status selesai mengikuti operasi dan readback, bukan simulasi. Tabel ini adalah kontrak target, bukan bukti semua baris selesai atau lulus tes perangkat.

**Penawaran SoundPad di build FIELD:** “Mau efek suara seru untuk SoundPad?” **[Mau] [Nanti]**.
Setelah Mau, worker membaca dan menyimpan empat WAV yang dipaketkan (Akh,
Faaah, Ketawa, Punch). Empat pad yang masih kosong dan default di halaman
pertama diisi tanpa menimpa pad buatan user. Tidak pernah autoplay; klaim
“siap” hanya setelah penerimaan PCM. Nanti menunda untuk sesi itu. Sumber
dan batas redistribusi ada di `assets/sfx-field/SOURCE-NOTICE.txt`.
