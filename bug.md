Saya sudah menemukan masalahnya.
#attachment:Pasted Image 
Jika nada F4 dipanjangkan hingga akhir birama 61, nada di ketukan pertama birama 62 hilang.
Jika nada F4 sedikir dipendekkan dan tidak menyentuh akhir birama 61, nada di ketukan pertama birama 62 tetap utuh.
Ini penyebab masalahnya. Saya ini masalah ini tidak ada meskipun nada dipanjangkan karena saya telah melakukan kuantisasi. 
Seharusnya player secara cerdas menyusun event
Begini:
A: Note on di 16, note off di 19
B: note on di 19, noteOff di 24

Meskipun secara data, noteOn di B lebih dahulu daripada noteOff di A, karena keduanya di tick yang sama, seharusnya player mendahulukan noteOff agar tidak mematikan nada yang seharusnya dimulai. Jadi, jika ada noteOn dan noteOff di tick yang sama, noteOff harus diproses lebih dahulu daripada noteOn

Saya pikir ini adalah bug bawaan dari versi sebelum modifikasi
