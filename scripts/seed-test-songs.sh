#!/bin/sh
# Non-destructively seed minimal song/type/author fixtures required by
# tests/pages/{20-song-search,30-song-multiselect}.sh and tests/e2e/*.test.ts.
# Never overwrites existing directories in var/song, var/song.types, or var/song.authors.
set -eu

REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
VAR_DIR="${VAR_DIR:-$REPO_ROOT/var}"

mkdir -p "$VAR_DIR/song" "$VAR_DIR/song.types" "$VAR_DIR/song.authors"

seed_ref() {
	dir="$VAR_DIR/$1/$2"
	name="$3"
	if [ -d "$dir" ]; then
		# Repair any trailing newline left by an earlier seeder run
		if [ -f "$dir/name" ]; then
			cur="$(cat "$dir/name")"
			if [ "$cur" = "$name" ]; then
				printf '%s' "$name" > "$dir/name"
			fi
		fi
		return 0
	fi
	mkdir -p "$dir"
	printf '%s' "$name" > "$dir/name"
}

seed_song() {
	id="$1"
	title="$2"
	author="$3"
	types="$4"
	yt="$5"
	lyrics="$6"
	dir="$VAR_DIR/song/$id"
	if [ -d "$dir" ]; then
		# Repair trailing newlines on single-line fields if seeded previously
		if [ -f "$dir/title" ] && [ "$(cat "$dir/title")" = "$title" ]; then
			printf '%s' "$title" > "$dir/title"
			[ -n "$author" ] && [ -f "$dir/author" ] && printf '%s' "$author" > "$dir/author"
			[ -n "$yt" ] && [ -f "$dir/yt" ] && printf '%s' "$yt" > "$dir/yt"
		fi
		return 0
	fi
	mkdir -p "$dir"
	printf '%s' "$title" > "$dir/title"
	[ -n "$author" ] && printf '%s' "$author" > "$dir/author"
	[ -n "$types" ] && printf '%s' "$types" > "$dir/type"
	[ -n "$yt" ] && printf '%s' "$yt" > "$dir/yt"
	printf '%s\n' "$lyrics" > "$dir/data.txt"
}

# Canonical song types (>25 entries so picker infinite scroll paginates cleanly)
seed_ref song.types natal "Natal"
seed_ref song.types comunhao "Comunhão"
seed_ref song.types saida "Saída"
seed_ref song.types louvor "Louvor"
seed_ref song.types animacao "Animação"
seed_ref song.types espirito_santo "Espírito Santo"
seed_ref song.types entry "Entry"
seed_ref song.types communion "Communion"
seed_ref song.types entrada "Entrada"
seed_ref song.types ato_penitencial "Ato Penitencial"
seed_ref song.types gloria "Glória"
seed_ref song.types salmo "Salmo"
seed_ref song.types aclamacao "Aclamação"
seed_ref song.types ofertorio "Ofertório"
seed_ref song.types santo "Santo"
seed_ref song.types paz "Paz"
seed_ref song.types cordeiro "Cordeiro"
seed_ref song.types acao_de_gracas "Ação de Graças"
seed_ref song.types adoracao "Adoração"
seed_ref song.types maria "Maria"
seed_ref song.types advento "Advento"
seed_ref song.types quaresma "Quaresma"
seed_ref song.types pascoa "Páscoa"
seed_ref song.types pentecostes "Pentecostes"
seed_ref song.types oracao "Oração"
seed_ref song.types missao "Missão"
seed_ref song.types meditacao "Meditação"
seed_ref song.types taize "Taizé"

# Canonical song authors
seed_ref song.authors joaquim_dos_santos "Joaquim dos Santos"
seed_ref song.authors azevedo_de_oliveira "Azevedo de Oliveira"
seed_ref song.authors j_p_martins "J. P. Martins"

# Core named test corpus
seed_song "a_alegria_esta_no_coracao" \
	"A alegria está no coração" \
	"" \
	"animacao" \
	"uATsjCPK49g" \
	"A
A alegria está no coração
D A G D
De quem já conhece a Jesus"

seed_song "abri_os_coracoes" \
	"Abri os Corações" \
	"joaquim_dos_santos" \
	"comunhao" \
	"" \
	"C G Am F
Abri os corações ao Senhor"

seed_song "coracao_adorador" \
	"Coração Adorador" \
	"joaquim_dos_santos" \
	"louvor" \
	"" \
	"G D Em C
Derrama sobre mim um coração adorador"

seed_song "alegremse_os_ceus_e_a_terra" \
	"Alegrem-se Os Céus e a Terra" \
	"azevedo_de_oliveira" \
	"natal
saida" \
	"bocYd2Bg8yg" \
	"Dm A7
Alegrem-se os Céus e a Terra"

seed_song "a_ele_a_gloria" \
	"A Ele a Glória" \
	"azevedo_de_oliveira" \
	"louvor" \
	"" \
	"Em C D Em
Porque d'Ele e por Ele são todas as coisas"

seed_song "estar_contigo" \
	"Estar contigo" \
	"" \
	"louvor" \
	"" \
	"C G Am F
Quero estar contigo sempre, Senhor"

seed_song "sopra_em_nos" \
	"Sopra em nós" \
	"" \
	"espirito_santo
animacao" \
	"3PzrPaurW2s" \
	"Bm A/C# D A
A minha alma tem sede
D A
De Ti, oh meu Deus"

seed_song "pra_te_adorar" \
	"Pra Te adorar" \
	"" \
	"louvor" \
	"595B59t-vOI" \
	"Dm Bb7 Gm A7
A minha alma tem sede
D A
De Ti, Senhor, pra Te adorar"

seed_song "nao_podemos_caminhar" \
	"Não podemos caminhar" \
	"" \
	"comunhao" \
	"xUdbJmBGTvk" \
	"E A E B
Não podemos caminhar com sede
E A B E
A alma tem fome e a minha vida é Tua"

seed_song "amazing_grace" \
	"Amazing Grace" \
	"" \
	"comunhao" \
	"dQw4w9WgXcQ" \
	"C G Am F
Amazing Grace, how sweet the sound
That saved a wretch like me"

seed_song "abba_part_frei_gilson" \
	"Abba (part. Frei Gilson)" \
	"" \
	"louvor" \
	"" \
	"C G Am F
Abba, Pai, eu pertenço a Ti
C G F
Em Teus braços quero descansar"

seed_song "abencoai_a_nossa_oferta" \
	"Abençoai a nossa oferta" \
	"" \
	"comunhao" \
	"" \
	"G D Em C
Abençoai, Senhor, a nossa oferta
G D G
Que hoje trazemos ao altar"

seed_song "a_bondade_do_senhor" \
	"A bondade do Senhor" \
	"" \
	"louvor" \
	"" \
	"D A Bm G
A bondade do Senhor dura para sempre
D A D
Louvai ao Senhor"

seed_song "fomos_resgatados" \
	"Fomos resgatados" \
	"" \
	"louvor" \
	"" \
	"E B C#m A
Fomos resgatados pelo sangue do Cordeiro
E B E
Cantamos glória ao Senhor"

# Additional deterministic pagination fixtures (>20 matching type=comunhao and q=Deus, >40 total)
i=1
while [ "$i" -le 22 ]; do
	num=$(printf '%02d' "$i")
	seed_song "deus_comunhao_$num" \
		"Deus de Amor $num" \
		"j_p_martins" \
		"comunhao" \
		"" \
		"C G Am F
Deus de amor, guia o nosso caminho $num"
	i=$((i + 1))
done
