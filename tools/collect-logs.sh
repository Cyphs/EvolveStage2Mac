#!/bin/sh
# Gathers the logs for a problem report into one zip on the Desktop, with personal details taken out.
#
#   ./tools/collect-logs.sh "/path/to/Wrapper.app"      Sikarugir
#   ./tools/collect-logs.sh "/path/to/bottle or prefix"  CrossOver, MetalSharp, Heroic, plain Wine
#
# It only reads the setup, and sends nothing. These are replaced with stand-ins like <player1> or <ip2>, the same one
# each time, so the logs still make sense: player names (yours and other players'), account and Steam IDs, internet
# addresses, email addresses, and your Mac's user and computer name. The account files are read to know what to
# look for, and are not put in the zip. Crash dumps can't be cleaned, so only their names are listed.
set -e
P="${1%/}"
[ -n "$P" ] || { echo "usage: $0 \"/path/to/Wrapper.app\"  (or the bottle or prefix folder)"; exit 1; }
if [ -d "$P/Contents/SharedSupport/prefix/drive_c" ]; then PFX="$P/Contents/SharedSupport/prefix"
elif [ -d "$P/drive_c" ]; then PFX="$P"
else echo "No Windows drive (drive_c) found in: $P"; exit 1; fi
C="$PFX/drive_c"
HERE="$(cd "$(dirname "$0")/.." && pwd)"

T="$(mktemp -d "${TMPDIR:-/tmp}/evolve-logs.XXXXXX")"
trap 'rm -rf "$T"' EXIT
NAME="evolve-logs-$(date +%Y%m%d-%H%M%S)"
RAW="$T/raw"; OUT="$T/$NAME"; IDS="$T/ids"
mkdir -p "$RAW" "$OUT" "$IDS"

# newest <count> <file>...
newest() { n="$1"; shift; ls -t "$@" 2>/dev/null | head -n "$n"; }
take() { while IFS= read -r f; do [ -f "$f" ] && cp "$f" "$RAW/$1$(basename "$f")"; done; return 0; }

newest 9 "$C"/drshim/*.log | take drshim_
newest 1 "$PFX/play.log" | take ""
found=""; k=0
for L in "$C"/users/*/AppData/Local/ModdedEvolveLauncher; do
  [ -d "$L" ] || continue
  U="${L%/AppData/Local/ModdedEvolveLauncher}"; [ -L "$U" ] && continue
  found=1; k=$((k+1)); pre=""; [ $k -gt 1 ] && pre="user${k}_"
  newest 3 "$L"/logs/launcher-*.log | take "$pre"
  newest 1 "$L"/logs/stage2-hook.log | take "$pre"
  newest 1 "$L"/logs/overlay.log | take "$pre"
  newest 4 "$L"/logs/game/root-Game-*.log | take "$pre"
  newest 3 "$L"/logs/problems/*.txt | take "${pre}problem_"
  newest 1 "$L"/support/runs.json | take "$pre"
  # the game's own log, in case it was never copied because everything was force quit
  if [ -f "$L/gamepath-stage2.txt" ]; then
    REL="$(tr -d '\r\n' < "$L/gamepath-stage2.txt" | sed -e 's/^[A-Za-z]://' -e 's/\\/\//g' -e 's/^\///')"
    newest 1 "$C/$(dirname "$(dirname "$(dirname "$REL")")")/Game.log" | take "${pre}current_"
  fi
  (cd "$L/logs" && ls -l crashdumps 2>/dev/null) > "$RAW/${pre}crashdump-names.txt" || true
  find "$L/identity" -type f -name '*.json' 2>/dev/null | while IFS= read -r f; do cp "$f" "$IDS/$k-$(basename "$f")"; done
  [ -f "$L/profile.json" ] && cp "$L/profile.json" "$IDS/$k-profile.json"
done
[ -n "$found" ] || { echo "The Modded Evolve client isn't in: $P"; exit 1; }

{
  echo "macOS $(sw_vers -productVersion) ($(sw_vers -buildVersion))"
  echo "$(sysctl -n hw.model), $(sysctl -n machdep.cpu.brand_string), $(($(sysctl -n hw.memsize) / 1073741824)) GB"
  echo "collected $(date '+%Y-%m-%d %H:%M:%S %z')"
  echo; echo "drshim folder:"; ls -l "$C/drshim" 2>/dev/null || echo "(none)"
  for f in winefix.dylib drshim.dll drwatch.exe drgate.dll; do
    [ -f "$C/drshim/$f" ] || continue
    src="$HERE/bin/$f"; [ "$f" = winefix.dylib ] && src="$HERE/metalsharp/$f"
    if cmp -s "$C/drshim/$f" "$src"; then echo "$f: same as this download"; else echo "$f: differs from this download"; fi
    xattr "$C/drshim/$f" 2>/dev/null | grep -q com.apple.quarantine && echo "$f: marked as downloaded (quarantine)"
  done
  echo; echo "client version:"; ls -d "$C"/users/*/AppData/Local/Programs/Modded*Evolve*/ 2>/dev/null | sed 's/.*Programs/Programs/'
} > "$RAW/info.txt" || true
[ -f "$P/Contents/Info.plist" ] && plutil -convert xml1 -o "$RAW/wrapper-Info.plist" "$P/Contents/Info.plist"

cat > "$T/redact.pl" <<'PERL'
use strict; use warnings; use JSON::PP; use Encode;
my ($raw, $out, $ids, @mac) = @ARGV;
sub slurp { open my $f, '<:raw', $_[0] or die "$_[0]: $!"; local $/; my $d = <$f>; defined $d ? $d : '' }
my (%name, %lit, %map, %n);
sub stand { my ($kind, $v) = @_; $map{$kind}{lc $v} ||= "<$kind" . ++$n{$kind} . ">" }

# your own name and IDs, from the account files
for my $f (glob("\Q$ids\E/*")) {
  my $j = eval { decode_json(slurp($f)) } or next; ref $j eq 'HASH' or next;
  $name{encode_utf8($j->{displayName})} = 1 if defined $j->{displayName} && length $j->{displayName};
  for (qw(launcherId privateId steamId)) { $lit{encode_utf8($j->{$_})} = 1 if defined $j->{$_} && length $j->{$_} >= 6 }
}
opendir my $d, $raw or die; my @files = sort grep { -f "$raw/$_" } readdir $d;
my %text = map { $_ => slurp("$raw/$_") } @files;

# names of everyone in the game's logs, from the lines that print them
my @who = (
  qr/\[LOBBY\] Player \d+, ([^\r\n]+?)\. Has control/, qr/(?:new player|user=) ?([^\r\n]+?), uid=/,
  qr/GetUserId\(\):([^\r\n]+?) online:/,  qr/\buser_([^\r\n]+?)(?: \(userSlot|\[User\]| rawTeam=| is now |'|\))/,
  qr/control:\d+ name:([^\r\n]+)/,        qr/<GameLobby> userId:\S+ name:([^\r\n]+?) team:/,
  qr/(?:for|of) user '([^'\r\n]+)'/,      qr/[Pp]layer '([^\r\n]+?)' (?:uid=|to )/,
  qr/find user ([^\r\n]+?) by Conn/,      qr/username ([^\r\n]+?) signedIn/,
  qr/slot tracking: player ([^\r\n]+?) \[/, qr/PerkOwner = \d+,([^\r\n]+)/, qr/User name: "([^"\r\n]+)"/,
  qr/steamId=\S* name="([^"\r\n]+)"/,
);
for my $t (values %text) { for my $re (@who) { while ($t =~ /$re/g) { my $v = $1; $v =~ s/^\s+|\s+$//g; $name{$v} = 1 if length $v } } }
delete @name{qw(default user none Sikarugir crossover)};

my (%word, %steam);
for my $v (keys %name) {
  my $s = stand('player', $v); $word{lc $v} = $s;
  my $u = eval { decode('UTF-8', $v, 1) }; next unless defined $u;
  (my $e = $u) =~ s/([^\x20-\x7e])/join '', map { sprintf '\\u%04x', $_ } unpack 'n*', encode('UTF-16BE', $1)/ge;
  $word{lc encode_utf8($e)} = $s;                    # the same name as JSON writes it
}
for my $v (grep { defined && length >= 3 } @mac) { $word{lc $v} ||= '<mac>' }
for my $v (keys %lit) { $word{lc $v} ||= stand('id', $v) }
# a Steam ID is also written as its last 32 bits, and in hex
for my $t (values %text) { $steam{$1} = 1 while $t =~ /(7656\d{13})/g }
$steam{$_} = 1 for grep { /^7656\d{13}$/ } keys %lit;
for my $v (keys %steam) {
  my $s = $word{$v} = stand('id', $v); my $low = $v & 0xffffffff;
  $word{$_} = $s for $low, sprintf('%x', $v), sprintf('%016x', $v), sprintf('%08x', $low);
}
my $alt = join '|', map { quotemeta } sort { length $b <=> length $a } keys %word;
my $words = length $alt ? qr/(?<![A-Za-z0-9])(0x)?($alt)(?![A-Za-z0-9])/i : undef;
my $local = qr/^(?:0|10|127|255)\.|^192\.168\.|^172\.(?:1[6-9]|2\d|3[01])\.|^169\.254\./;

sub clean {
  my $t = shift;
  $t =~ s/(7656\d{13})/$word{$1}/g;                   # also when it is glued to other text
  $t =~ s/$words/$word{lc $2}/g if $words;
  $t =~ s{([/\\]users[/\\]+)(?!(?:Shared|Public|Sikarugir|crossover)\b)[^/\\\r\n"'<>|:]+}{$1<mac>}gi;
  $t =~ s/[A-Za-z0-9._%+-]+\@[A-Za-z0-9.-]+\.[A-Za-z]{2,}/<email>/g;
  $t =~ s/\beyJ[A-Za-z0-9_-]{8,}(?:\.[A-Za-z0-9_-]+)*/<token>/g;
  $t =~ s/(Bearer\s+)[^\s"']+/$1<token>/gi;
  $t =~ s/\b([0-9a-f]{8}-(?:[0-9a-f]{4}-){3}[0-9a-f]{12})\b/stand('guid', $1)/gei;
  $t =~ s/(?<![0-9a-f])([0-9a-f]{24,})(?![0-9a-f])/stand('hex', $1)/gei;
  $t =~ s/(?<![\d.])(\d{15,20})(?![\d.])/stand('id', $1)/ge;
  $t =~ s/(?<![\d.])((?:\d{1,3}\.){3}\d{1,3})(?![\d.])/my $v = $1; $v =~ $local ? $v : stand('ip', $v)/ge;
  $t =~ s/(?<![0-9a-f:])((?:[0-9a-f]{1,4}:){4,7}[0-9a-f]{1,4}|(?:[0-9a-f]{1,4}:){2,6}(?::[0-9a-f]{1,4}){1,5})(?![0-9a-f:])/stand('ip', $1)/gei;
  $t
}
for my $f (@files) {
  my $t = clean($text{$f});
  # Look again before anything is written.
  die "Something personal was left in $f, so no zip was made. Please report this.\n"
    if ($words && $t =~ $words) || $t =~ /7656\d{13}/;
  open my $o, '>:raw', "$out/" . clean($f) or die $!; print $o $t; close $o or die $!;
}
printf "Replaced: %s\n", join(', ', map { "$n{$_} $_" . ($n{$_} == 1 ? '' : 's') } sort keys %n) || 'nothing';
PERL
/usr/bin/perl "$T/redact.pl" "$RAW" "$OUT" "$IDS" "$(id -un)" "$(id -F)" "$(hostname -s)" \
  "$(scutil --get ComputerName 2>/dev/null)" "$(scutil --get LocalHostName 2>/dev/null)"

ZIP="$HOME/Desktop/$NAME.zip"
(cd "$T" && zip -qr "$ZIP" "$NAME")
echo "Saved $ZIP ($(($(stat -f %z "$ZIP") / 1024)) KB)"
echo "Have a look through it before you send it: the script catches what it knows about, not everything imaginable."
open -R "$ZIP" 2>/dev/null || true
