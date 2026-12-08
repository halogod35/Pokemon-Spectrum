# tools/kanto_import/KantoEvents.pm -- PS-100: the story import (object / bg / coord events, map scripts, text,
# shared scripts, sprites, trainers, flags and vars) of pokefirered's Kanto maps, driven by kanto_import.pl
# when it is given --events <map list>. Everything here is a mechanical translation of pokefirered's data
# through the tables next to this file (specials.tsv, shared_ids.tsv, trainers.tsv, script_constants.tsv,
# text.tsv) and the stable id allocations it records (kanto_ids.tsv, kanto_sprites.tsv). The pokefirered
# files are data: nothing is executed from that checkout. Perl core modules only.
#
# Naming: every imported label gets the prefix "Kanto" (PalletTown_EventScript_X -> KantoPalletTown_EventScript_X,
# EventScript_Return -> KantoEventScript_Return), flags FLAG_KANTO_*, vars VAR_KANTO_*, trainers TRAINER_KANTO_*,
# local ids LOCALID_KANTO_*, sprites OBJ_EVENT_GFX_KANTO_*, metatile labels METATILE_Kanto*. Engine-shared ids
# (FLAG_TEMP_*, VAR_TEMP_*, VAR_0x800x, VAR_RESULT, ...) and the rows of shared_ids.tsv keep Emerald's name.
package KantoEvents;
use strict;
use warnings;
use JSON::PP;
use File::Basename qw(dirname basename);

my %C;                    # context from the driver (see init)
my ($frlg, $repo, $toolDir);
my $PFX = 'Kanto';        # label / symbol prefix
my $UPFX = 'KANTO';       # constant prefix

sub err  { $C{err}->(@_) }
sub note { $C{note}->(@_) }
sub info { $C{info}->(@_) }
sub slurp { my $f = shift; open my $h, '<', $f or die "cannot read $f: $!\n"; binmode $h; local $/; my $d = <$h>; close $h; $d =~ s/\r\n/\n/g; return $d }
sub slurp_raw { my $f = shift; open my $h, '<', $f or die "cannot read $f: $!\n"; binmode $h; local $/; my $d = <$h>; close $h; return $d }
sub defines { my ($file, $prefix) = @_; my %d; for (split /\n/, slurp($file)) { $d{$1} = 1 if /^#define\s+($prefix\w*)\b/ } return \%d } # presence (a value of 0 would be false)
sub define_values { my ($file, $prefix) = @_; my %d; for (split /\n/, slurp($file)) { $d{$1} = $2 if /^#define\s+($prefix\w*)\s+(\d+)\s*(\/\/.*)?$/ } return \%d } # numeric values only
sub read_tsv
{
    my $f = shift; my %t; my @order;
    return (\%t, \@order) unless -f $f;
    for (split /\n/, slurp($f))
    {
        next if /^\s*(#|$)/;
        my ($from, $to, $noteText) = split /\t/;
        $t{$from} = { to => $to // '', note => $noteText // '' };
        push @order, $from;
    }
    return (\%t, \@order);
}
sub jstr { my $s = shift; $s =~ s/(["\\])/\\$1/g; return "\"$s\"" }
sub png_size { my $d = slurp_raw(shift); return unpack("NN", substr($d, 16, 8)) } # PS-105: width and height of a PNG (its IHDR)

# ---------------------------------------------------------------------------------------------
# Tables and definitions
# ---------------------------------------------------------------------------------------------
my ($specialsTable, $sharedIds, $trainersTable, $scriptConsts, $textTable, $constTable, $sharedLabels);
my %extraRoots;                     # FRLG map => [labels] (extra_roots.tsv: scripts pokefirered's C code starts)
my @sharedRoots;                    # labels imported without a map (shared_roots.tsv, PS-104: the new-game script, Oak's speech text)
my %linePatches;                    # FRLG label => [ [from line, to line, note] ] (line_patches.tsv)
my %linePatched;                    # label => { from line => times applied }
my (%idAlloc, @idAllocOrder);       # FLAG_KANTO_* / VAR_KANTO_* -> offset (kanto_ids.tsv)
my (%spriteAlloc, @spriteAllocOrder); # OBJ_EVENT_GFX_KANTO_* -> index (kanto_sprites.tsv)
my %fr;   # pokefirered definitions
my %our;  # this repository's definitions
my (%frTrainer, %frParty, %frInfo, %frPicTable, %frPicPath, %frGfxInfo, %frPngOpts, %frMetatile);
my %frSpecials; my %ourSpecials; my %ourMacros; my %ourMovementMacros; my %ourLabels; my %ourConstants; my %ourJsonConstants; my %ourCharmapNames; my %ourCharmapChars;
# PS-105: pokefirered's multichoice lists (src/script_menu.c) and C strings (src/strings.c: gText_X = _("...")), its in-game
# trades (src/data/ingame_trades.h, the FIRERED branches) and their mail, and the ids the engine's C code needs (engine_ids.tsv)
my (%frMultiList, %frMultiItems, %frCString, %frTrade, @frTradeOrder, @frTradeMail, @engineIds);

# pokefirered script sources: label -> { file, scope, lines }, macros -> pseudo labels "__macro__<name>"
my (%label, %fileEqus, %fileOrder);
sub index_script_file
{
    my ($file, $scope) = @_;
    return unless -f $file;
    my ($cur, $inMacro, $n) = (undef, undef, 0);
    for my $line (split /\n/, slurp($file))
    {
        $n++;
        if ($inMacro) { push @{$label{$inMacro}{lines}}, $line; $inMacro = undef if $line =~ /^\s*\.endm\b/; next }
        # PS-105: a map's local .macro is keyed by scope (GAS macros are global, so two maps may define the same name:
        # emit_labels prefixes a map's macros with the map name; find_macro() resolves a call to the right one)
        if ($line =~ /^\s*\.macro\s+(\w+)/) { $inMacro = macro_key($scope, $1); $label{$inMacro} = { file => $file, scope => $scope, lines => [$line], line => $n, macro => $1 }; $cur = undef; next }
        if ($line =~ /^\s*\.(?:equ|set)\s+(\w+)\s*,\s*(.*?)\s*$/) { push @{$fileEqus{$file}}, [$1, $2]; next } # PS-105: .set aliases (REWARD_TYPE, SWITCH1_ID, ...) like .equ
        next if $line =~ /^\s*\.include/;
        if ($line =~ /^(\w+)::?\s*(@.*)?$/)
        {
            $cur = $1;
            if (exists $label{$cur}) { $label{$cur}{dup}++ } else { $label{$cur} = { file => $file, scope => $scope, lines => [], line => $n } }
            next;
        }
        push @{$label{$cur}{lines}}, $line if defined $cur;
    }
}
sub macro_key { my ($scope, $name) = @_; return "__macro__${scope}__$name" }
# the macro a line in $scope calls: the scope's own definition, else a shared one
sub find_macro { my ($scope, $name) = @_; for my $k (macro_key($scope // 'shared', $name), macro_key('shared', $name)) { return $k if exists $label{$k} } return undef }
# PS-105: the name a pokefirered map-local macro is emitted under (prefixed with the map, so two maps' walk_to_gym never clash)
sub emitted_macro_name { my $k = shift; my $l = $label{$k}; return $l->{scope} =~ /^map:(\w+)$/ ? "${PFX}$1_$l->{macro}" : $l->{macro} }

sub init
{
    my $ctx = shift; %C = %$ctx;
    ($frlg, $repo, $toolDir) = ($C{frlg}, $C{repo}, $C{toolDir});
    ($specialsTable) = read_tsv("$toolDir/specials.tsv");
    ($sharedIds)     = read_tsv("$toolDir/shared_ids.tsv");
    ($trainersTable) = read_tsv("$toolDir/trainers.tsv");
    ($scriptConsts)  = read_tsv("$toolDir/script_constants.tsv");
    ($textTable)     = read_tsv("$toolDir/text.tsv");
    ($constTable)    = read_tsv("$toolDir/constants.tsv");
    for (split /\n/, slurp("$toolDir/extra_roots.tsv")) { next if /^\s*(#|$)/; my ($m, $l) = split /\t/; push @{$extraRoots{$m}}, $l }
    for (split /\n/, slurp("$toolDir/shared_roots.tsv")) { next if /^\s*(#|$)/; my ($l) = split /\t/; push @sharedRoots, $l } # PS-104
    for (split /\n/, slurp("$toolDir/line_patches.tsv")) { next if /^\s*(#|$)/; my ($l, $from, $to, $why) = split /\t/; push @{$linePatches{$l}}, [$from, $to, $why // ''] } # PS-102
    {
        my ($t, $o) = read_tsv("$toolDir/kanto_ids.tsv");
        for (@$o) { $idAlloc{$_} = hex($t->{$_}{to}); push @idAllocOrder, $_ }
        ($t, $o) = read_tsv("$toolDir/kanto_sprites.tsv");
        for (@$o) { $spriteAlloc{$_} = $t->{$_}{to} + 0; push @spriteAllocOrder, $_ }
    }
    %fr = (
        flags    => defines("$frlg/include/constants/flags.h", 'FLAG_'),
        vars     => defines("$frlg/include/constants/vars.h", 'VAR_'),
        items    => defines("$frlg/include/constants/items.h", 'ITEM_'),
        gfx      => defines("$frlg/include/constants/event_objects.h", 'OBJ_EVENT_GFX_'),
        trainers => defines("$frlg/include/constants/opponents.h", 'TRAINER_'),
    );
    $fr{trainers} = define_values("$frlg/include/constants/opponents.h", 'TRAINER_'); # name => id (the numeric defines only, not TRAINERS_COUNT etc.)
    delete $fr{trainers}{$_} for grep { /_COUNT$/ } keys %{$fr{trainers}};
    ($sharedLabels) = read_tsv("$toolDir/shared_labels.tsv");
    %our = (
        flags    => defines("$repo/include/constants/flags.h", 'FLAG_'),
        vars     => defines("$repo/include/constants/vars.h", 'VAR_'),
        items    => defines("$repo/include/constants/items.h", 'ITEM_'),
        gfx      => defines("$repo/include/constants/event_objects.h", 'OBJ_EVENT_GFX_'),
        movement => defines("$repo/include/constants/event_object_movement.h", 'MOVEMENT_TYPE_'),
        species  => defines("$repo/include/constants/species.h", 'SPECIES_'),
        moves    => defines("$repo/include/constants/moves.h", 'MOVE_'),
        songs    => defines("$repo/include/constants/songs.h", '(?:MUS|SE)_'),
        classes  => emerald_trainer_defines('TRAINER_CLASS_'), # PS-106: Emerald's own, not the classes / pics an earlier run generated
        pics     => emerald_trainer_defines('TRAINER_PIC_'),
        tutors   => defines("$repo/include/constants/party_menu.h", 'TUTOR_MOVE_'),
    );
    init_trainer_graphics(); # PS-106
    for (split /\n/, slurp("$frlg/data/specials.inc")) { $frSpecials{$1} = 1 if /def_special\s+(\w+)/ }
    for (split /\n/, slurp("$repo/data/specials.inc")) { $ourSpecials{$1} = 1 if /def_special\s+(\w+)/ }
    for (split /\n/, slurp("$repo/asm/macros/event.inc")) { $ourMacros{$1} = 1 if /^\s*\.macro\s+(\w+)/ }
    for (split /\n/, slurp("$repo/asm/macros/movement.inc")) { $ourMovementMacros{$1} = 1 if /^\s*create_movement_action\s+(\w+)/ || /^\s*\.macro\s+(\w+)/ }
    for (split /\n/, slurp("$repo/asm/macros/map.inc")) { $ourMacros{$1} = 1 if /^\s*\.macro\s+(\w+)/ } # map_script, map_script_2
    for my $f ("$repo/data/event_scripts.s", glob("$repo/data/scripts/*.inc"), glob("$repo/data/text/*.inc"), glob("$repo/data/maps/*/scripts.inc"))
    {
        next if $f =~ /kanto_shared\.inc$/ || $f =~ m{/data/maps/Kanto};
        for (split /\n/, slurp($f)) { $ourLabels{$1} = 1 if /^(\w+)::?\s*(\/\*.*|@.*)?$/ }
    }
    # PS-105: only the constants the assembled scripts can see count: the headers data/event_scripts.s #includes (and what
    # those include), not every header under include/constants (NEWS_REWARD_* lives in mystery_gift.h, which the .s did not
    # include: GAS then treated it as an undefined symbol, "non-constant expression in .if"); plus the asm macro files
    my (@constFiles, %seenInc);
    my $walk; $walk = sub { my $f = shift; return if $seenInc{$f}++ || !-f $f; push @constFiles, $f; for (split /\n/, slurp($f)) { $walk->("$repo/include/$1") if /^\s*#\s*include\s+"((?:constants|config)[^"]*\.h|[^"\/]*\.h)"/ } };
    for (split /\n/, slurp("$repo/data/event_scripts.s")) { $walk->("$repo/include/$1") if /^\s*#\s*include\s+"([^"]+\.h)"/ }
    for my $f (@constFiles, "$repo/asm/macros/event.inc", "$repo/asm/macros/movement.inc", "$repo/asm/macros.inc")
    {
        for (split /\n/, slurp($f)) { $ourConstants{$1} = 1 if /^\s*#define\s+([A-Za-z_]\w*)/ || /^\s*([A-Z][A-Z0-9_]*)\s*=/ || /^\s*\.set\s+([A-Z][A-Z0-9_]*)/ || /^\s+([A-Z][A-Z0-9_]+),?\s*(\/\/.*)?$/ }
    }
    # the map.json fields (trainer_type, player_facing_dir) are resolved by mapjson against every header, as before
    for my $f (glob("$repo/include/constants/*.h"), glob("$repo/include/constants/*/*.h"))
    {
        for (split /\n/, slurp($f)) { $ourJsonConstants{$1} = 1 if /^\s*#define\s+([A-Za-z_]\w*)/ || /^\s+([A-Z][A-Z0-9_]+),?\s*(\/\/.*)?$/ }
    }
    for (split /\n/, slurp("$repo/charmap.txt"))
    {
        if (/^'(.*?)'\s*=/) { my $ch = $1; $ch =~ s/^\\'$/'/; utf8::decode($ch); $ourCharmapChars{$ch} = 1 } # code points: the files are UTF-8 bytes
        elsif (/^([A-Za-z_][A-Za-z0-9_]*)\s*=/) { $ourCharmapNames{$1} = 1 }
    }
    for (split /\n/, slurp("$frlg/include/constants/metatile_labels.h")) { $frMetatile{$1} = $2 if /^#define\s+(METATILE_\w+)\s+(0x[0-9A-Fa-f]+|\d+)/ }

    # pokefirered trainers and parties (raw text per entry)
    {
        my $t = slurp("$frlg/src/data/trainers.h");
        while ($t =~ /(\[(TRAINER_\w+)\]\s*=\s*\{.*?\n\s*\},?)/sg) { $frTrainer{$2} = $1 }
        my $p = slurp("$frlg/src/data/trainer_parties.h");
        # PS-105: a party is two brace levels deep ({ {mon, .moves = {...}}, ... }), and pokefirered's placeholder parties sit on one line ({DUMMY_TRAINER_MON};)
        while ($p =~ /(static const struct (TrainerMon\w+) (sParty_\w+)\[\] = \{(?:[^{}]|\{(?:[^{}]|\{[^{}]*\})*\})*\};)/sg) { $frParty{$3} = { text => $1, kind => $2 } }
    }
    # pokefirered sprites: gfx id -> info symbol -> fields, pic tables, pic paths, gbagfx options
    {
        my $ptr = slurp("$frlg/src/data/object_events/object_event_graphics_info_pointers.h");
        while ($ptr =~ /\[(OBJ_EVENT_GFX_\w+)\]\s*=\s*&(gObjectEventGraphicsInfo_\w+)/g) { $frGfxInfo{$1} = $2 }
        my $inf = slurp("$frlg/src/data/object_events/object_event_graphics_info.h");
        while ($inf =~ /const struct ObjectEventGraphicsInfo (gObjectEventGraphicsInfo_\w+) = \{(.*?)\};/sg)
        {
            my ($sym, $body) = ($1, $2); my %f;
            while ($body =~ /\.(\w+)\s*=\s*([^,\n]+?)\s*,?\s*(?:\n|$)/g) { my ($k, $v) = ($1, $2); $v =~ s/,\s*$//; $f{$k} = $v }
            $frInfo{$sym} = \%f;
        }
        my $pic = slurp("$frlg/src/data/object_events/object_event_pic_tables.h");
        while ($pic =~ /static const struct SpriteFrameImage (sPicTable_\w+)\[\] = \{(.*?)\};/sg)
        {
            my ($sym, $body) = ($1, $2);
            $frPicTable{$sym} = [ grep { /\S/ } map { s/^\s+|\s+$//gr } split /\n/, $body ];
        }
        my $g = slurp("$frlg/src/data/object_events/object_event_graphics.h");
        while ($g =~ /const u16 (gObjectEventPic_\w+)\[\] = INCBIN_U16\("([^"]+)\.4bpp"\)/g) { $frPicPath{$1} = $2 }
        my $rules = slurp("$frlg/spritesheet_rules.mk");
        while ($rules =~ /^\$\(OBJEVENTGFXDIR\)\/(\S+)\.4bpp: %\.4bpp: %\.png\n\t\$\(GFX\) \$< \$@ (.*?)\s*$/mg) { $frPngOpts{"graphics/object_events/pics/$1"} = $2 }
    }
    # PS-105: pokefirered's multichoice lists, [MULTICHOICE_X] = MULTICHOICE(sMultichoiceList_Y) and the lists' text symbols
    {
        my $t = slurp("$frlg/src/script_menu.c");
        while ($t =~ /\[(MULTICHOICE_\w+)\]\s*=\s*MULTICHOICE\((\w+)\)/g) { $frMultiList{$1} = $2 }
        while ($t =~ /static const struct MenuAction (sMultichoiceList_\w+)\[\]\s*=\s*\{(.*?)\};/sg) { my ($sym, $body) = ($1, $2); $frMultiItems{$sym} = [ $body =~ /\{\s*(\w+)\s*\}/g ] }
        for my $f ("$frlg/src/strings.c") { for (split /\n/, slurp($f)) { $frCString{$1} = $2 if /^const u8 (\w+)\[\]\s*=\s*_\("((?:[^"\\]|\\.)*)"\);/ } }
    }
    # PS-105: pokefirered's in-game trades (FireRed's branch of the FIRERED / LEAFGREEN #ifs) and their mail
    {
        my $t = slurp("$frlg/src/data/ingame_trades.h");
        $t =~ s/^#if defined\(FIRERED\)\n(.*?)^#elif defined\(LEAFGREEN\)\n.*?^#endif\n/$1/msg;
        err("pokefirered src/data/ingame_trades.h: a FIRERED / LEAFGREEN conditional was not resolved") if $t =~ /^#(?:if|elif|endif)/m;
        while ($t =~ /\[(INGAME_TRADE_\w+)\]\s*=\s*\{(.*?)\n\s*\}/sg) { $frTrade{$1} = $2; push @frTradeOrder, $1 }
        if ($t =~ /sInGameTradeMailMessages\[\]\[\d+\]\s*=\s*\{(.*)\};/s) { my $m = $1; while ($m =~ /\{([^{}]*)\}/g) { push @frTradeMail, [ grep { /\S/ } map { s/^\s+|\s+$//gr } split /,/, $1 ] } }
    }
    for (split /\n/, slurp("$toolDir/engine_ids.tsv")) { next if /^\s*(#|$)/; my ($id) = split /\t/; push @engineIds, $id } # PS-105
    # pokefirered script sources
    for my $f (glob("$frlg/data/scripts/*.inc"), glob("$frlg/data/text/*.inc"), "$frlg/data/event_scripts.s") { index_script_file($f, 'shared') }
    for my $d (glob("$frlg/data/maps/*")) { my $m = basename($d); index_script_file("$d/scripts.inc", "map:$m"); index_script_file("$d/text.inc", "map:$m") }
    my $i = 0;
    for my $f (glob("$frlg/data/scripts/*.inc"), glob("$frlg/data/text/*.inc"), "$frlg/data/event_scripts.s") { $fileOrder{$f} = $i++ }
    # table sanity
    for my $k (sort keys %$trainersTable) { my $to = $trainersTable->{$k}{to}; next if $k eq 'rival_name'; err("trainers.tsv: $k -> $to is not a TRAINER_CLASS_ / TRAINER_PIC_ here") unless $our{classes}{$to} || $our{pics}{$to} }
    for my $k (sort keys %$sharedIds) { my $to = $sharedIds->{$k}{to}; err("shared_ids.tsv: $k -> $to is neither an Emerald flag / var nor a KANTO name") unless $our{flags}{$to} || $our{vars}{$to} || $to =~ /^(FLAG|VAR)_${UPFX}_/ }
    for my $k (sort keys %$sharedLabels) { my $to = $sharedLabels->{$k}{to}; err("shared_labels.tsv: $k -> $to is not a script label here") unless $ourLabels{$to}; err("shared_labels.tsv: $k is not a pokefirered label") unless exists $label{$k} }
    for my $l (@sharedRoots) { err("shared_roots.tsv: $l is not a pokefirered label") unless exists $label{$l}; err("shared_roots.tsv: $l is a map's label, not a shared one (use extra_roots.tsv)") if exists $label{$l} && $label{$l}{scope} ne 'shared' } # PS-104
}

# ---------------------------------------------------------------------------------------------
# PS-106: trainer pictures and classes. Every pokefirered front picture a Kanto trainer uses is imported as
# TRAINER_PIC_KANTO_<name> (FireRed's own art, also where Emerald has a picture of the same name); a pokefirered class
# without a TRAINER_CLASS_ of the same name here is imported as TRAINER_CLASS_<name> with FireRed's class name and prize
# money. Both are appended after Emerald's (Emerald's numbers never move), in pokefirered's order. A trainers.tsv row
# still wins over the import (an Emerald stand-in), so a class or picture can be borrowed again on purpose.
# ---------------------------------------------------------------------------------------------
my $TRAINER_PICS_BEGIN = '// KANTO_PICS_BEGIN';
my $TRAINER_PICS_END = '// KANTO_PICS_END';
my $TRAINER_CLASSES_BEGIN = '// KANTO_CLASSES_BEGIN';
my $TRAINER_CLASSES_END = '// KANTO_CLASSES_END';
my $TRAINER_GFX_DIR = 'graphics/trainers/kanto'; # owned by the converter (removed and rewritten every --events run)
my ($ourPicNext, $ourClassNext);   # the first free TRAINER_PIC_ / TRAINER_CLASS_ value after Emerald's
my (%frPicValue, %frClassValue, %frPicCoords, %frPicGfx, %frPicPal, %frPicSize, %frPicAnimOk, %frClassName, %frClassMoney, %ourClassName);
my $frMoneyDefault;
# this repository's TRAINER_CLASS_ / TRAINER_PIC_ defines outside the generated blocks (Emerald's); records the next free value
sub emerald_trainer_defines
{
    my $prefix = shift;
    my $t = slurp("$repo/include/constants/trainers.h");
    $t =~ s/^\Q$TRAINER_PICS_BEGIN\E.*?^\Q$TRAINER_PICS_END\E[^\n]*\n//ms;
    $t =~ s/^\Q$TRAINER_CLASSES_BEGIN\E.*?^\Q$TRAINER_CLASSES_END\E[^\n]*\n//ms;
    my (%d, $max);
    for (split /\n/, $t)
    {
        next unless /^#define\s+($prefix\w*)\s+(0x[0-9A-Fa-f]+|\d+)\b/;
        my ($name, $raw) = ($1, $2);
        $d{$name} = 1;
        my $v = $raw =~ /^0x/i ? hex($raw) : $raw;
        $max = $v if !defined $max || $v > $max;
    }
    if ($prefix eq 'TRAINER_PIC_') { $ourPicNext = ($max // -1) + 1 } else { $ourClassNext = ($max // -1) + 1 }
    return \%d;
}
sub init_trainer_graphics
{
    for (split /\n/, slurp("$frlg/include/constants/trainers.h"))
    {
        $frPicValue{$1} = $2 if /^#define\s+(TRAINER_PIC_\w+)\s+(\d+)\s*$/;
        $frClassValue{$1} = $2 if /^#define\s+(TRAINER_CLASS_\w+)\s+(\d+)\s*$/;
    }
    my $t = slurp("$frlg/src/data/trainer_graphics/front_pic_tables.h");
    # gTrainerFrontPicCoords is positional in pokefirered (entry n is picture n)
    if ($t =~ /gTrainerFrontPicCoords\[\]\s*=\s*\{(.*?)\n\};/s)
    {
        my @coords = $1 =~ /\{(\s*\.size\s*=\s*\d+\s*,\s*\.y_offset\s*=\s*\d+\s*)\}/g;
        my %byValue = reverse %frPicValue;
        for my $i (0 .. $#coords) { my ($s, $y) = $coords[$i] =~ /(\d+)\D+(\d+)/; $frPicCoords{$byValue{$i}} = [$s, $y] if $byValue{$i} }
    }
    else { err("pokefirered src/data/trainer_graphics/front_pic_tables.h: no gTrainerFrontPicCoords") }
    while ($t =~ /TRAINER_SPRITE\((\w+),\s*(\w+),\s*(\w+)\)/g) { $frPicGfx{"TRAINER_PIC_$1"} = $2; $frPicSize{"TRAINER_PIC_$1"} = $3 }
    while ($t =~ /TRAINER_PAL\((\w+),\s*(\w+)\)/g) { $frPicPal{"TRAINER_PIC_$1"} = $2 }
    # symbol -> source picture / palette (the .4bpp.lz / .gbapal.lz targets name the .png / .pal)
    my $g = slurp("$frlg/src/data/graphics/trainers.h");
    my %path;
    while ($g =~ /const u32 (\w+)\[\]\s*=\s*INCBIN_U32\("([^"]+)"\)/g) { $path{$1} = $2 }
    for my $p (keys %frPicGfx) { my $f = $path{$frPicGfx{$p}} // ''; $f =~ s/\.4bpp\.lz$/.png/; $frPicGfx{$p} = [$frPicGfx{$p}, $f] }
    for my $p (keys %frPicPal) { my $f = $path{$frPicPal{$p}} // ''; $f =~ s/\.gbapal\.lz$/.pal/; $frPicPal{$p} = [$frPicPal{$p}, $f] }
    # every pokefirered front picture animation is the one-frame sAnim_GeneralFrame0, as Emerald's; anything else is reported
    my $anims = slurp("$frlg/src/data/trainer_graphics/front_pic_anims.h");
    my %animBody;
    while ($anims =~ /static const union AnimCmd \*const (sAnims_\w+)\[\]\s*=\s*\{(.*?)\};/sg) { $animBody{$1} = $2 }
    while ($anims =~ /\[(TRAINER_PIC_\w+)\]\s*=\s*(sAnims_\w+)/g)
    {
        my ($pic, $sym) = ($1, $2);
        (my $body = $animBody{$sym} // '') =~ s/\s+//g;
        $frPicAnimOk{$pic} = $body =~ /^sAnim_GeneralFrame0,?$/ ? 1 : 0;
    }
    # class names and prize money
    for (split /\n/, slurp("$frlg/src/data/text/trainer_class_names.h")) { $frClassName{$1} = $2 if /\[(TRAINER_CLASS_\w+)\]\s*=\s*_\("((?:[^"\\]|\\.)*)"\)/ }
    for (split /\n/, slurp("$repo/src/data/text/trainer_class_names.h")) { $ourClassName{$1} = $2 if /\[(TRAINER_CLASS_\w+)\]\s*=\s*_\("((?:[^"\\]|\\.)*)"\)/ }
    my $m = slurp("$frlg/src/battle_main.c");
    if ($m =~ /gTrainerMoneyTable\[\]\s*=\s*\{(.*?)\n\};/s)
    {
        my $body = $1;
        while ($body =~ /\{\s*(TRAINER_CLASS_\w+)\s*,\s*(\d+)\s*\}/g) { $frClassMoney{$1} = $2 }
        ($frMoneyDefault) = $body =~ /\{\s*0xFF\s*,\s*(\d+)\s*\}/;
    }
    else { err("pokefirered src/battle_main.c: no gTrainerMoneyTable") }
}

# ---------------------------------------------------------------------------------------------
# Id allocation (stable across runs: kanto_ids.tsv / kanto_sprites.tsv)
# ---------------------------------------------------------------------------------------------
my (%sharedIdUsed, %flagsUsed, %varsUsed, %trainersUsed, %spritesUsed, %metatilesUsed, %localIdsDefined, %localIdsUsed, %specialsUsed, %stubsUsed, %macrosShimmed, %sharedUsed);
my (%multichoiceUsed, %tradesUsed, %scriptConstsUsed, %macroAliased, %localMacroRenamed); # PS-105
my %stubKind; # our stub / port name => 'stub' (a plain no-op), 'stubwait' (re-enables the script next frame, for a pokefirered special that is followed by waitstate; PS-104 BUG-025), 'port'
my %pendingNewIds; # name => kind, allocated at the end (sorted, so a run is deterministic)
sub kanto_flag { my $n = shift; $flagsUsed{$n} = 1; $pendingNewIds{$n} = 'flag' unless exists $idAlloc{$n}; return $n }
sub kanto_var  { my $n = shift; $varsUsed{$n} = 1; $pendingNewIds{$n} = 'var' unless exists $idAlloc{$n}; return $n }
sub allocate_ids
{
    my ($nextFlag, $nextVar) = (0, 0);
    for (keys %idAlloc) { if (/^FLAG_/) { $nextFlag = $idAlloc{$_} + 1 if $idAlloc{$_} >= $nextFlag } else { $nextVar = $idAlloc{$_} + 1 if $idAlloc{$_} >= $nextVar } }
    for my $n (sort keys %pendingNewIds)
    {
        next if exists $idAlloc{$n};
        $idAlloc{$n} = $pendingNewIds{$n} eq 'flag' ? $nextFlag++ : $nextVar++;
        push @idAllocOrder, $n;
    }
    %pendingNewIds = ();
    my $flagsAvail = $C{eventFlagsExtCount}; my $varsAvail = $C{varsExtCount};
    err("FLAG_KANTO_* overflow: $nextFlag flags allocated, EVENT_FLAGS_EXT holds $flagsAvail") if $nextFlag > $flagsAvail;
    err("VAR_KANTO_* overflow: $nextVar vars allocated, VARS_EXT holds $varsAvail") if $nextVar > $varsAvail;
}

# ---------------------------------------------------------------------------------------------
# Token translation
# ---------------------------------------------------------------------------------------------
my %ENGINE_VARS = map { $_ => 1 } qw(VAR_RESULT VAR_FACING VAR_LAST_TALKED);
my %KEEP_LOCALIDS = map { $_ => 1 } qw(LOCALID_PLAYER LOCALID_CAMERA LOCALID_NONE);
# pokefirered field-move objects keep Emerald's sprite and script (PS-096 kept rocks and trees that way; the card keeps boulders the same way)
my %FIELD_OBJECTS = (
    OBJ_EVENT_GFX_ROCK_SMASH_ROCK  => { gfx => 'OBJ_EVENT_GFX_BREAKABLE_ROCK',   script => 'EventScript_RockSmash',       what => 'rocks' },
    OBJ_EVENT_GFX_CUT_TREE         => { gfx => 'OBJ_EVENT_GFX_CUTTABLE_TREE',    script => 'EventScript_CutTree',         what => 'trees' },
    OBJ_EVENT_GFX_PUSHABLE_BOULDER => { gfx => 'OBJ_EVENT_GFX_PUSHABLE_BOULDER', script => 'EventScript_StrengthBoulder', what => 'boulders' },
);
my %fieldObjectScripts = map { $FIELD_OBJECTS{$_}{script} => 1 } keys %FIELD_OBJECTS;
# the macro shims in asm/macros/event.inc (hand-written, PS-100) and the imported labels they call
my %MACRO_DEPS = (giveitem_msg => ['Std_ReceivedItem'], msgreceiveditem => ['Std_ReceivedItem'], putitemaway => ['Std_PutItemAway'], set_gym_trainers => ['EventScript_SetGymTrainers']);
my %SHIM_MACROS = map { $_ => 1 } qw(famechecker goto_if_questlog set_gym_trainers giveitem_msg msgreceiveditem putitemaway trainerbattle_earlyrival checkmonmodernfatefulencounter setmonmodernfatefulencounter);
my %NOP_MACRO_ARGS = map { $_ => 1 } qw(famechecker goto_if_questlog); # their arguments are not emitted: FAMECHECKER_* etc. need no definition here

# a pokefirered label gets the Kanto prefix, unless shared_labels.tsv says Emerald's own script of the same meaning is used;
# a global data label (gOakSpeech_Text_X, gNameChoice_Red) keeps its g in front: gKantoOakSpeech_Text_X (PS-104)
sub kanto_label { my $l = shift; return $sharedLabels->{$l}{to} if exists $sharedLabels->{$l}; return "g$PFX" . substr($l, 1) if $l =~ /^g[A-Z]/; return $PFX . $l }

sub translate_music
{
    my $mus = shift;
    (my $rg = $mus) =~ s/^MUS_/MUS_RG_/;
    return $rg if $our{songs}{$rg};
    return $mus if $our{songs}{$mus};
    return $constTable->{$mus}{to} if exists $constTable->{$mus} && $our{songs}{$constTable->{$mus}{to}};
    return undef;
}

sub translate_flag
{
    my ($f, $where) = @_;
    return $f if $f =~ /^FLAG_TEMP_/;
    if (exists $sharedIds->{$f}) { $sharedIdUsed{$f} = $sharedIds->{$f}{to}; return $sharedIds->{$f}{to} =~ /^FLAG_${UPFX}_/ ? kanto_flag($sharedIds->{$f}{to}) : $sharedIds->{$f}{to} }
    if ($f =~ /^FLAG_WORLD_MAP_(\w+)$/)
    {
        # PS-105: pokefirered names the flag after the map (FLAG_WORLD_MAP_INDIGO_PLATEAU_EXTERIOR); the visited flag is the
        # map's section's (FLAG_VISITED_KANTO_INDIGO_PLATEAU), so the driver's map -> visited flag table decides first
        return $C{worldMapFlags}{$f} if $C{worldMapFlags}{$f};
        my $visited = "FLAG_VISITED_${UPFX}_$1";
        return $visited if $C{visitedFlags}{$visited};
        return kanto_flag("FLAG_${UPFX}_WORLD_MAP_$1");
    }
    err("$where: flag $f is not defined in pokefirered") unless $fr{flags}{$f};
    (my $rest = $f) =~ s/^FLAG_//;
    return kanto_flag("FLAG_${UPFX}_$rest");
}
sub translate_var
{
    my ($v, $where) = @_;
    return $v if $v =~ /^VAR_TEMP_|^VAR_0x8|^VAR_OBJ_GFX_ID_/ || $ENGINE_VARS{$v};
    if (exists $sharedIds->{$v}) { $sharedIdUsed{$v} = $sharedIds->{$v}{to}; return $sharedIds->{$v}{to} =~ /^VAR_${UPFX}_/ ? kanto_var($sharedIds->{$v}{to}) : $sharedIds->{$v}{to} }
    err("$where: var $v is not defined in pokefirered") unless $fr{vars}{$v};
    (my $rest = $v) =~ s/^VAR_//;
    return kanto_var("VAR_${UPFX}_$rest");
}
sub translate_gfx
{
    my ($g, $where) = @_;
    return $g if $g =~ /^OBJ_EVENT_GFX_VAR/ || $g =~ /^\d+$/;
    return $FIELD_OBJECTS{$g}{gfx} if $FIELD_OBJECTS{$g};
    unless ($fr{gfx}{$g}) { err("$where: sprite $g is not defined in pokefirered"); return $g }
    unless ($frGfxInfo{$g}) { err("$where: sprite $g has no graphics info in pokefirered"); return $g }
    (my $rest = $g) =~ s/^OBJ_EVENT_GFX_//;
    my $ours = "OBJ_EVENT_GFX_${UPFX}_$rest";
    $spritesUsed{$ours} = $g;
    return $ours;
}
sub translate_special
{
    my ($s, $where) = @_;
    $specialsUsed{$s}++;
    my $row = $specialsTable->{$s};
    if ($row)
    {
        my $to = $row->{to};
        if ($to eq 'same') { err("specials.tsv: $s is marked 'same' but is not in data/specials.inc") unless $ourSpecials{$s}; return $s }
        if ($to =~ /^(stub|stubwait|port):(\w+)$/) { $stubsUsed{$2}{$s}++; $stubKind{$2} = $1; err("specials.tsv: $s -> $2 is not registered in data/specials.inc (src/kanto_specials.c)") unless $ourSpecials{$2}; return $2 }
        if ($to =~ /^=(\w+)$/) { err("specials.tsv: $s -> $1 is not in data/specials.inc") unless $ourSpecials{$1}; return $1 }
        err("specials.tsv: $s has an unknown action '$to' (same / =Name / stub:KantoName / stubwait:KantoName / port:KantoName)");
        return $s;
    }
    return $s if $ourSpecials{$s}; # the same name here: treated as the same meaning (reported)
    err("$where: special $s has no Emerald twin and no row in specials.tsv (" . ($frSpecials{$s} ? "pokefirered special" : "not even a pokefirered special") . ")");
    return $s;
}
sub translate_token
{
    my ($tok, $where, $opt) = @_;
    return $tok if $tok =~ /^\d/;                                   # numbers (0x0, 12)
    if (exists $label{$tok}) { $sharedUsed{$tok} = 1 if $label{$tok}{scope} eq 'shared'; return kanto_label($tok) }
    return $tok unless $tok =~ /^[A-Z][A-Z0-9_]*$/ || $tok =~ /^METATILE_/;  # macro names, lowercase words
    return $tok if $tok =~ /^(TRUE|FALSE|YES|NO|NULL)$/;
    if ($tok =~ /^FLAG_/) { return translate_flag($tok, $where) }
    if ($tok =~ /^VAR_/) { return translate_var($tok, $where) }
    if ($tok =~ /^TRAINER_/ && exists $fr{trainers}{$tok}) { $trainersUsed{$tok} = 1; (my $r = $tok) =~ s/^TRAINER_//; return "TRAINER_${UPFX}_$r" }
    if ($tok =~ /^LOCALID_/) { return $tok if $KEEP_LOCALIDS{$tok}; (my $r = $tok) =~ s/^LOCALID_//; my $l = "LOCALID_${UPFX}_$r"; $localIdsUsed{$l} = $where; return $l }
    if ($tok =~ /^OBJ_EVENT_GFX_/) { return translate_gfx($tok, $where) }
    # PS-105: an explicit row wins over the generic rules below (LAYOUT_*_CURRENT_STOPPED, LISTMENU_*, SEAGALLOP_*, the badge std strings)
    if (exists $scriptConsts->{$tok}) { $scriptConstsUsed{$tok} = 1; return $scriptConsts->{$tok}{to} }
    # PS-105: pokefirered's multichoice lists and in-game trades are imported as MULTI_KANTO_* / INGAME_TRADE_KANTO_* (finish_multichoice / finish_trades)
    if ($tok =~ /^MULTICHOICE_(\w+)$/) { err("$where: $tok is not a pokefirered multichoice list (src/script_menu.c)") unless $frMultiList{$tok}; $multichoiceUsed{$tok} = 1; return "MULTI_${UPFX}_$1" }
    if ($tok =~ /^INGAME_TRADE_(\w+)$/) { err("$where: $tok is not a pokefirered in-game trade (src/data/ingame_trades.h)") unless $frTrade{$tok}; $tradesUsed{$tok} = 1; return "INGAME_TRADE_${UPFX}_$1" }
    if ($tok =~ /^MAP_/)
    {
        return $tok if $ourConstants{$tok} && !$C{frIdToName}{$tok};            # MAP_SCRIPT_*, MAP_DYNAMIC, MAP_GROUP ...
        if (my $name = $C{frIdToName}{$tok}) { return $C{our_map_id}->($tok) }
        err("$where: $tok is a pokefirered map outside the import"); return $tok;
    }
    if ($tok =~ /^HEAL_LOCATION_(\w+)$/) { my $h = "HEAL_LOCATION_${UPFX}_$1"; err("$where: $h is not an imported heal location") unless $C{healIds}{$h} || $tok eq 'HEAL_LOCATION_NONE'; return $tok eq 'HEAL_LOCATION_NONE' ? $tok : $h }
    if ($tok =~ /^LAYOUT_(\w+)$/) { my $l = "LAYOUT_${UPFX}_$1"; err("$where: $l is not an imported layout") unless $C{layoutIds}{$l}; return $l }
    if ($tok =~ /^METATILE_(\w+)$/) { err("$where: $tok is not in pokefirered's metatile_labels.h") unless exists $frMetatile{$tok}; $metatilesUsed{$tok} = 1; return "METATILE_${PFX}$1" }
    if ($tok =~ /^(MUS|SE)_/) { my $m = translate_music($tok); unless (defined $m) { err("$where: $tok has no track here (constants.tsv)"); return $tok } return $m }
    if ($tok =~ /^ITEM_((TM|HM)\d\d)_\w+$/) { return "ITEM_$1" }
    if ($tok =~ /^MOVETUTOR_(\w+)$/) { my $t = "TUTOR_MOVE_$1"; err("$where: $t is not a tutor move here") unless $our{tutors}{$t}; return $t }
    if ($tok =~ /^(HELPCONTEXT|FAMECHECKER|FCPICKSTATE|QL_)/) { return '0' } # help system / fame checker: no-op shims ignore the value
    return $tok if $ourConstants{$tok} || $our{items}{$tok} || $our{species}{$tok} || $our{moves}{$tok} || $our{movement}{$tok} || $ourMacros{$tok};
    return $tok if $ourCharmapNames{$tok};                             # STR_VAR_1 etc.: preproc resolves charmap names in scripts
    return $tok if $opt && $opt->{equs}{$tok};                         # a .equ alias of the same file (copied with it)
    return $constTable->{$tok}{to} if exists $constTable->{$tok} && $ourConstants{$constTable->{$tok}{to}};
    err("$where: constant $tok is not defined here (script_constants.tsv / constants.tsv)");
    return $tok;
}
sub translate_code_tokens
{
    my ($code, $where, $opt) = @_;
    $code =~ s/\b([A-Za-z_]\w*)\b/translate_token($1, $where, $opt)/ge;
    return $code;
}

# .string "..." : charmap differences, placeholders, every character must exist here
sub translate_string
{
    my ($text, $where) = @_;
    for my $from (sort { length($b) <=> length($a) } keys %$textTable) { my $to = $textTable->{$from}{to}; $text =~ s/\Q$from\E/$to/g }
    $text =~ s/\{((?:MUS|SE)_[A-Z0-9_]+)\}/'{' . (translate_music_placeholder($1, $where)) . '}'/ge;
    $text =~ s/\{(PLAY_BGM\s+)((?:MUS|SE)_[A-Z0-9_]+)\}/'{' . $1 . (translate_music_placeholder($2, $where)) . '}'/ge; # PS-105: {PLAY_BGM MUS_X} (the gym leaders' intro text)
    my $check = $text;
    utf8::decode($check); # per-character check on code points (the files are UTF-8 bytes, written back as they are)
    $check =~ s/\\[nlp"]//g;
    while ($check =~ /\{([A-Z][A-Z0-9_]*)[^}]*\}/g) { err("$where: text placeholder {$1} is not in our charmap") unless $ourCharmapNames{$1} }
    $check =~ s/\{[^}]*\}//g;
    $check =~ s/\$$//;
    for my $ch (split //, $check) { next if $ourCharmapChars{$ch} || $ch eq '$'; my $bytes = $ch; utf8::encode($bytes); err("$where: character '$bytes' (U+" . sprintf("%04X", ord $ch) . ") is not in our charmap (text.tsv)"); $text =~ s/\Q$bytes\E/?/g }
    return $text;
}
# PS-105: pokefirered's scripts were assembled by devkitARM's GAS, which splits macro arguments on whitespace too; ours
# (x86 binutils) splits on commas only. Two pokefirered habits therefore need normalising: an expression with spaces as
# one argument ("goto_if_ge VAR_TEMP_1, (MAX_COINS + 1) - 500, Label": our GAS saw five arguments) loses its spaces,
# and two arguments separated by a space alone ("call_if_not_defeated TRAINER_X Label", "case 1 Label") get their comma.
# Only arguments with whitespace that is not alignment after a comma are touched, so the rest of the output stays as it was.
my %argsNormalized;
sub normalize_macro_args
{
    my ($args, $where) = @_;
    return $args unless $args =~ /[^,\s]\s+[^,\s]/;
    my @out;
    for my $p (split /,/, $args, -1)
    {
        (my $t = $p) =~ s/^\s+|\s+$//g;
        if ($t =~ /\s/)
        {
            if ($t =~ /[-+*\/|&<>()]/) { $t =~ s/\s+//g; $argsNormalized{expression}++ }
            else { my @parts = split /\s+/, $t; $argsNormalized{comma}++; note("$where: pokefirered separates macro arguments with a space here (" . join(" ", @parts) . "); a comma is written"); push @out, @parts; next }
        }
        push @out, $t;
    }
    return " " . join(", ", @out);
}
sub translate_music_placeholder
{
    my ($m, $where) = @_;
    (my $rg = $m) =~ s/^MUS_/MUS_RG_/;
    return $rg if $ourCharmapNames{$rg};
    return $m if $ourCharmapNames{$m};
    err("$where: text placeholder {$m} has no song name in our charmap");
    return $m;
}

# one script line
sub translate_line
{
    my ($line, $where, $opt) = @_;
    if ($opt && $opt->{label} && $linePatches{$opt->{label}})
    {
        for my $p (@{$linePatches{$opt->{label}}})
        {
            if ($line =~ /^(\s*)\Q$p->[0]\E\s*$/) { $linePatched{$opt->{label}}{$p->[0]}++; $line = $1 . $p->[1] . " @ line_patches.tsv (PS-102): " . $p->[2]; last }
        }
    }
    return $line if $line !~ /\S/ || $line =~ /^\s*@/;
    if ($line =~ /^(\s*\.string\s+)"(.*)"(\s*(?:@.*)?)$/) { return $1 . '"' . translate_string($2, $where) . '"' . $3 }
    if ($line =~ /^(\w+)(::?)(\s*(?:@.*)?)$/) { return kanto_label($1) . $2 . $3 }
    my ($code, $comment) = $line =~ /^([^@]*?)(\s*@.*)?$/;
    $comment //= '';
    if ($code =~ /^(\s*\.(?:equ|set)\s+\w+\s*,\s*)(.*)$/) { return $1 . translate_code_tokens($2, $where, $opt) . $comment }
    if ($code =~ /^\s*\.(macro|endm|ifdef|ifndef|else|endif|align|if)\b/) { return $line }
    if ($code =~ /^\s*#\s*(ifdef|ifndef|if|else|endif)\b/) { return $line } # C preprocessor conditionals (#ifdef BUGFIX): event_scripts.s runs through cpp here too
    if ($code =~ /^(\s*)(\w+)(.*)$/)
    {
        my ($ind, $mac, $args) = ($1, $2, $3);
        # PS-105: a macro defined by the imported pokefirered scripts (a map's own, else a shared one) is emitted under its
        # prefixed name (emitted_macro_name), so the call is renamed with it
        my $scope = $opt->{label} && $label{$opt->{label}} ? $label{$opt->{label}}{scope} : 'shared';
        if (!$ourMacros{$mac} && !$ourMovementMacros{$mac} && (my $mk = find_macro($scope, $mac)))
        {
            my $emitted = emitted_macro_name($mk);
            $localMacroRenamed{$mac} = $emitted if $emitted ne $mac;
            return $ind . $emitted . translate_code_tokens($args, $where, $opt) . $comment;
        }
        # the macro must exist here: an event macro, a movement macro or a shim
        unless ($ourMacros{$mac} || $ourMovementMacros{$mac} || $mac =~ /^\./)
        {
            # PS-105: a pokefirered movement macro with another name here (walk_slower_left) through constants.tsv
            if (exists $constTable->{$mac} && ($ourMovementMacros{$constTable->{$mac}{to}} || $ourMacros{$constTable->{$mac}{to}})) { $macroAliased{$mac} = $constTable->{$mac}{to}; $mac = $constTable->{$mac}{to} }
            else
            {
                err("$where: '$mac' is not a script macro here" . ($SHIM_MACROS{$mac} ? " (the PS-100 shim is missing from asm/macros/event.inc)" : " (constants.tsv can map a movement macro)"));
                return $line;
            }
        }
        $macrosShimmed{$mac}++ if $SHIM_MACROS{$mac};
        return $line if $NOP_MACRO_ARGS{$mac};
        if ($mac eq 'setworldmapflag' && $args =~ /^\s+(FLAG_\w+)\s*$/) { return "${ind}setflag " . translate_flag($1, $where) . $comment }
        if ($mac eq 'special' && $args =~ /^(\s+)(\w+)\s*$/) { return "${ind}special$1" . translate_special($2, $where) . $comment }
        if ($mac eq 'specialvar' && $args =~ /^(\s+)(\w+)(\s*,\s*)(\w+)\s*$/) { return "${ind}specialvar$1" . translate_code_tokens($2, $where, $opt) . $3 . translate_special($4, $where) . $comment }
        return $ind . $mac . translate_code_tokens(normalize_macro_args($args, $where), $where, $opt) . $comment;
    }
    return translate_code_tokens($code, $where, $opt) . $comment;
}

# ---------------------------------------------------------------------------------------------
# Closure: every label an event map needs
# ---------------------------------------------------------------------------------------------
my %needed;          # label => 1 (all event maps)
my %neededByMap;     # map => { label => 1 }
sub closure_from
{
    my ($roots, $m) = @_;
    my @queue = @$roots;
    while (my $l = shift @queue)
    {
        next if $neededByMap{$m}{$l};
        if (exists $sharedLabels->{$l}) { $sharedUsed{$l} = 1; next } # Emerald's own script is used (shared_labels.tsv)
        unless (exists $label{$l}) { err("map $m: script label $l is defined nowhere in pokefirered"); next }
        $neededByMap{$m}{$l} = 1; $needed{$l} = 1;
        my $file = $label{$l}{file};
        for my $line (@{$label{$l}{lines}})
        {
            next if $line =~ /^\s*\.string/ || $line =~ /^\s*@/;
            (my $code = $line) =~ s/@.*//;
            if ($code =~ /^\s*(\w+)/) { my $mac = $1; my $mk = $ourMacros{$mac} || $ourMovementMacros{$mac} ? undef : find_macro($label{$l}{scope}, $mac); push @queue, $mk if $mk; push @queue, @{$MACRO_DEPS{$mac}} if $MACRO_DEPS{$mac}; next if $NOP_MACRO_ARGS{$mac} }
            for my $tok ($code =~ /\b([A-Za-z_]\w*)\b/g) { push @queue, $tok if exists $label{$tok} && !$neededByMap{$m}{$tok} }
        }
    }
}

# ---------------------------------------------------------------------------------------------
# Per map: events (map.json entries) and scripts.inc text
# ---------------------------------------------------------------------------------------------
my %perMap; # m => { objects, coord, bg, counts }
my %fieldObjectCounts;
sub map_events
{
    my ($m) = @_;
    return $perMap{$m} if $perMap{$m}; # PS-105: the driver computes every event map's closure first, then emits (see map_scripts)
    my $fr = $C{maps}{$m}{fr};
    my $where = "map $m";
    my (@objects, @coords, @bgs);
    my %counts = (npc => 0, trainer => 0, item => 0, hidden => 0, sign => 0, trigger => 0, clone => 0, invisible => 0);
    my @roots = ("${m}_MapScripts", @{$extraRoots{$m} || []});
    err("$where: ${m}_MapScripts is not defined in pokefirered") unless exists $label{"${m}_MapScripts"};
    my $i = 0;
    for my $o (@{$fr->{object_events} || []})
    {
        $i++;
        my $w = "$where object $i" . (defined $o->{local_id} ? " ($o->{local_id})" : "") . " at ($o->{x},$o->{y})";
        if (($o->{type} // 'object') eq 'clone') { $counts{clone}++; note("$w: a clone of $o->{target_map}'s object dropped (no clone object events in this engine)"); next }
        my $g = $o->{graphics_id} // '0';
        my $script = $o->{script} // '0x0';
        my $gfx = translate_gfx($g, $w);
        if ($FIELD_OBJECTS{$g})
        {
            $fieldObjectCounts{$FIELD_OBJECTS{$g}{what}}++;
            note("$w: pokefirered script $script replaced by Emerald's $FIELD_OBJECTS{$g}{script}") if $script ne $FIELD_OBJECTS{$g}{script} && $script ne '0x0';
            $script = $FIELD_OBJECTS{$g}{script};
        }
        elsif ($script ne '0x0') { push @roots, $script; $script = kanto_label($script); $counts{($o->{trainer_type} // '') ne 'TRAINER_TYPE_NONE' ? 'trainer' : $g eq 'OBJ_EVENT_GFX_ITEM_BALL' ? 'item' : $g eq '0' ? 'invisible' : 'npc'}++ }
        else { $counts{$g eq '0' ? 'invisible' : 'npc'}++ }
        my $flag = translate_code_tokens($o->{flag} // '0', $w);
        my $mt = $o->{movement_type} // 'MOVEMENT_TYPE_NONE';
        unless ($our{movement}{$mt}) { if (exists $constTable->{$mt} && $our{movement}{$constTable->{$mt}{to}}) { note("$w: $mt -> $constTable->{$mt}{to} (constants.tsv)"); $mt = $constTable->{$mt}{to} } else { err("$w: movement type $mt does not exist here (constants.tsv)") } }
        my $tt = $o->{trainer_type} // 'TRAINER_TYPE_NONE';
        if ($tt =~ /^FLAG_/)
        {
            # PS-105: pokefirered's Seafoam Islands / Victory Road Strength boulders keep the hide flag of the boulder on the floor
            # below in trainer_type (GetBoulderRevealFlagByLocalIdAndMap); the engine port (field_control_avatar.c
            # HandleBoulderFallThroughHole) reads it from the same field here, so the flag is translated like any other
            $tt = translate_flag($tt, $w);
            note("$w: a Strength boulder whose trainer_type is the reveal flag $tt of the boulder below (cleared when this one falls through a hole)");
        }
        else { err("$w: trainer type $tt does not exist here") unless $ourJsonConstants{$tt} }
        my $sight = translate_code_tokens($o->{trainer_sight_or_berry_tree_id} // '0', $w);
        my @lines = ("    {");
        if (defined $o->{local_id}) { my $lid = translate_token($o->{local_id}, $w); err("$w: local id $lid is defined twice") if $localIdsDefined{$lid}; $localIdsDefined{$lid} = $m; push @lines, "      \"local_id\": \"$lid\"," }
        push @lines,
            "      \"graphics_id\": \"$gfx\",",
            "      \"x\": $o->{x},",
            "      \"y\": $o->{y},",
            "      \"elevation\": " . ($o->{elevation} // 0) . ",",
            "      \"movement_type\": \"$mt\",",
            "      \"movement_range_x\": " . ($o->{movement_range_x} // 0) . ",",
            "      \"movement_range_y\": " . ($o->{movement_range_y} // 0) . ",",
            "      \"trainer_type\": \"$tt\",",
            "      \"trainer_sight_or_berry_tree_id\": " . jstr($sight) . ",",
            "      \"script\": \"$script\",",
            "      \"flag\": \"$flag\"",
            "    }";
        push @objects, join("\n", @lines);
    }
    $i = 0;
    for my $c (@{$fr->{coord_events} || []})
    {
        $i++;
        my $w = "$where trigger $i at ($c->{x},$c->{y})";
        my $type = $c->{type} // 'trigger';
        if ($type ne 'trigger') { err("$w: coord event type $type is not handled"); next }
        my $script = $c->{script} // '0x0';
        if ($script ne '0x0') { push @roots, $script; $script = kanto_label($script) }
        my $var = translate_code_tokens($c->{var} // 'VAR_TEMP_0', $w);
        $counts{trigger}++;
        push @coords, join("\n", "    {", "      \"type\": \"trigger\",", "      \"x\": $c->{x},", "      \"y\": $c->{y},", "      \"elevation\": " . ($c->{elevation} // 0) . ",",
                           "      \"var\": \"$var\",", "      \"var_value\": " . jstr(translate_code_tokens("" . ($c->{var_value} // '0'), $w)) . ",", "      \"script\": \"$script\"", "    }");
    }
    $i = 0;
    for my $b (@{$fr->{bg_events} || []})
    {
        $i++;
        my $w = "$where bg event $i at ($b->{x},$b->{y})";
        if ($b->{type} eq 'sign')
        {
            my $script = $b->{script} // '0x0';
            if ($script ne '0x0') { push @roots, $script; $script = kanto_label($script) }
            err("$w: facing $b->{player_facing_dir} does not exist here") unless $ourJsonConstants{$b->{player_facing_dir} // ''};
            $counts{sign}++;
            push @bgs, join("\n", "    {", "      \"type\": \"sign\",", "      \"x\": $b->{x},", "      \"y\": $b->{y},", "      \"elevation\": " . ($b->{elevation} // 0) . ",",
                            "      \"player_facing_dir\": \"$b->{player_facing_dir}\",", "      \"script\": \"$script\"", "    }");
        }
        elsif ($b->{type} eq 'hidden_item')
        {
            my $item = translate_token($b->{item} // 'ITEM_NONE', $w);
            err("$w: item $item does not exist here") unless $our{items}{$item};
            my $flag = translate_flag($b->{flag} // '', $w);
            note("$w: hidden $item x$b->{quantity}: Emerald's hidden items have no quantity, one is given") if ($b->{quantity} // 1) > 1;
            note("$w: hidden $item is 'underfoot' in pokefirered (Itemfinder only); here it is found like any hidden item") if $b->{underfoot};
            $counts{hidden}++;
            push @bgs, join("\n", "    {", "      \"type\": \"hidden_item\",", "      \"x\": $b->{x},", "      \"y\": $b->{y},", "      \"elevation\": " . ($b->{elevation} // 0) . ",",
                            "      \"item\": \"$item\",", "      \"flag\": \"$flag\"", "    }");
        }
        else { err("$w: bg event type $b->{type} is not handled") }
    }
    closure_from(\@roots, $m);
    $perMap{$m} = { objects => \@objects, coords => \@coords, bgs => \@bgs, counts => \%counts };
    return $perMap{$m};
}

# the text of data/maps/Kanto<m>/scripts.inc: the map's own labels in pokefirered's order (scripts.inc, then
# text.inc), translated; labels of other files go to kanto_shared.inc (or that map's file when it is imported too)
sub emit_labels
{
    my ($labels, $where) = @_;
    my (@out, %equs);
    my %files;
    for my $l (@$labels) { $files{$label{$l}{file}} = 1 }
    for my $f (sort { ($fileOrder{$a} // 9999) <=> ($fileOrder{$b} // 9999) || $a cmp $b } keys %files)
    {
        for my $e (@{$fileEqus{$f} || []}) { $equs{$e->[0]} = 1 }
    }
    my $opt = { equs => \%equs };
    my $lastFile = '';
    for my $l (sort { ($fileOrder{$label{$a}{file}} // 9999) <=> ($fileOrder{$label{$b}{file}} // 9999) || $label{$a}{file} cmp $label{$b}{file} || $label{$a}{line} <=> $label{$b}{line} } @$labels)
    {
        my $f = $label{$l}{file};
        if ($f ne $lastFile)
        {
            (my $rel = $f) =~ s/^\Q$frlg\E\///;
            push @out, "", "@ --- from pokefirered $rel ---";
            for my $e (@{$fileEqus{$f} || []})
            {
                # PS-105: an alias that is already a constant here (pokefirered's event_scripts.s `.set TRUE, 1`) must not be
                # re-defined: cpp expands the name first and GAS / preproc would see ".equ 1, 1"
                if ($ourConstants{$e->[0]}) { note("$where ($rel .equ $e->[0]): already a constant here, not emitted"); next }
                push @out, "\t.equ $e->[0], " . translate_code_tokens($e->[1], "$where ($rel .equ $e->[0])", $opt);
            }
            $lastFile = $f;
        }
        if ($label{$l}{macro})
        {
            # PS-105: a map's local macro is emitted as Kanto<Map>_<name> (GAS macros are global); its body resolves calls in the map's scope
            my $emitted = emitted_macro_name($l);
            $opt->{label} = $l;
            push @out, "";
            push @out, map { my $t = translate_line($_, "$where (macro $label{$l}{macro})", $opt); $t =~ s/^(\s*\.macro\s+)\w+/$1$emitted/; $t } @{$label{$l}{lines}};
            delete $opt->{label};
            next;
        }
        push @out, "", kanto_label($l) . "::";
        my @body = @{$label{$l}{lines}};
        pop @body while @body && $body[-1] !~ /\S/;
        $opt->{label} = $l;
        my @translated = map { translate_line($_, "$where ($l)", $opt) } @body;
        check_stub_waitstate(\@translated, "$where ($l)");
        push @out, @translated;
        delete $opt->{label};
    }
    return join("\n", @out) . "\n";
}

# PS-104 (BUG-025): a pokefirered special that starts something and is followed by `waitstate` (the old man's tutorial
# battle) must not be stubbed as a plain no-op: the waitstate would wait for a ScriptContext_Enable that never comes and
# freeze the game. Such a special takes a `stubwait:` row (KantoStub_Resume re-enables the script on the next frame).
sub check_stub_waitstate
{
    my ($lines, $where) = @_;
    for my $i (0 .. $#$lines)
    {
        next unless $lines->[$i] =~ /^\s*special\s+(\w+)/;
        my $special = $1;
        my $kind = $stubKind{$special} or next;
        my $next = $i + 1 <= $#$lines ? $lines->[$i + 1] : '';
        my $followedByWait = $next =~ /^\s*waitstate\b/ ? 1 : 0;
        err("$where: 'special $special' (a plain stub) is followed by waitstate, which would never be released: give the pokefirered special a stubwait: row in specials.tsv (KantoStub_Resume)") if $kind eq 'stub' && $followedByWait;
        note("$where: 'special $special' (a stubwait: stub) is not followed by waitstate; a plain stub: row would do") if $kind eq 'stubwait' && !$followedByWait;
    }
}

sub map_scripts
{
    my ($m) = @_;
    # PS-105: every label this map's files define that ANY imported map or shared script needs (not only this map's own
    # closure): pokefirered keeps Route 21 North's trainer texts in Route 21 South's text.inc, the move tutors' texts in
    # Cinnabar's lab, ... The driver runs every map's closure before the first map is emitted.
    my @own = grep { $label{$_}{scope} eq "map:$m" } keys %needed;
    my $text = "@ Generated by tools/kanto_import/kanto_import.pl --events (PS-100) from pokefirered data/maps/$m/scripts.inc + text.inc.\n"
             . "@ pokefirered's labels carry the Kanto prefix; flags, vars, trainers, local ids and specials are translated\n"
             . "@ (tools/kanto_import/README.md). Edit the converter or its tables, not this file.\n";
    $text .= emit_labels(\@own, "map $m");
    return $text;
}

# ---------------------------------------------------------------------------------------------
# After every map: shared scripts, ids, sprites, trainers, metatile labels
# ---------------------------------------------------------------------------------------------
sub finish
{
    my ($eventMaps) = @_;
    my %isEventMap = map { $_ => 1 } @$eventMaps;
    # PS-104: labels this engine's C code needs whatever the map list (the new-game script, Oak's speech text)
    closure_from(\@sharedRoots, 'shared roots (shared_roots.tsv)');
    # shared labels: scope 'shared' or a map that is not an event map
    my @shared = grep { my $s = $label{$_}{scope}; $s eq 'shared' || ($s =~ /^map:(\w+)$/ && !$isEventMap{$1}) } keys %needed;
    my @otherMaps = grep { $label{$_}{scope} =~ /^map:(\w+)$/ && !$isEventMap{$1} } @shared;
    my $sharedText = "@ Generated by tools/kanto_import/kanto_import.pl --events (PS-100): the pokefirered shared scripts and text\n"
                   . "@ (data/scripts, data/text, data/event_scripts.s" . (@otherMaps ? ", and labels of maps outside the event import" : "") . ") that the imported Kanto maps\n"
                   . "@ reference, with the Kanto prefix. The macro shims giveitem_msg / msgreceiveditem / putitemaway / set_gym_trainers\n"
                   . "@ (asm/macros/event.inc) call KantoStd_ReceivedItem / KantoStd_PutItemAway / KantoEventScript_SetGymTrainers from here.\n"
                   . "\t.set FIRERED, 1 @ pokefirered's .ifdef FIRERED branches (FireRed data, like the wild encounters of PS-097)\n";
    $sharedText .= emit_labels(\@shared, "shared scripts");
    $C{queue_write}->("$repo/data/scripts/kanto_shared.inc", $sharedText);
    for my $mac (grep { $MACRO_DEPS{$_} } keys %macrosShimmed) { for my $dep (@{$MACRO_DEPS{$mac}}) { err("macro $mac needs $dep but it was not imported") unless $needed{$dep} } }
    # local ids referenced by scripts must be defined by an imported map's objects
    for my $l (sort keys %localIdsUsed) { err("$localIdsUsed{$l}: $l is not an object of any imported map (mapjson defines the LOCALID_ names from map.json)") unless $localIdsDefined{$l} }
    # line_patches.tsv: a row whose label was imported but whose line was not found is a stale patch (pokefirered changed)
    for my $l (sort keys %linePatches) { next unless $needed{$l}; for my $p (@{$linePatches{$l}}) { err("line_patches.tsv: label $l has no line '$p->[0]' any more") unless $linePatched{$l}{$p->[0]} } }
    # PS-105: ids the engine's C code uses without any script naming them (engine_ids.tsv), allocated like the scripts' ids
    for my $id (@engineIds) { if ($id =~ /^FLAG_/) { translate_flag($id, 'engine_ids.tsv') } elsif ($id =~ /^VAR_/) { translate_var($id, 'engine_ids.tsv') } else { err("engine_ids.tsv: $id is neither a FLAG_ nor a VAR_") } }
    allocate_ids();
    # kanto_ids.tsv / kanto_sprites.tsv (stable allocations)
    {
        my $t = "# PS-100: FLAG_KANTO_* / VAR_KANTO_* offsets (hex) from EVENT_FLAGS_EXT_START / VARS_EXT_START, allocated by\n# tools/kanto_import/kanto_import.pl --events. Append-only: a name keeps its id forever (saves hold them). Never edit by hand.\n";
        $t .= sprintf("%s\t0x%X\n", $_, $idAlloc{$_}) for @idAllocOrder;
        $C{queue_write}->("$toolDir/kanto_ids.tsv", $t);
    }
    my @flagLines = map { sprintf("#define %-50s (EVENT_FLAGS_EXT_START + 0x%X)", $_, $idAlloc{$_}) } grep { /^FLAG_/ } @idAllocOrder;
    my @varLines  = map { sprintf("#define %-50s (VARS_EXT_START + 0x%X)", $_, $idAlloc{$_}) } grep { /^VAR_/ } @idAllocOrder;
    my $hdr = "// PS-100: generated by tools/kanto_import/kanto_import.pl --events from pokefirered's names (tools/kanto_import/kanto_ids.tsv keeps the ids stable)\n";
    $C{replace_marked_block}->("$repo/include/constants/flags.h", "// KANTO_EVENTS_BEGIN", "// KANTO_EVENTS_END", $hdr . join("\n", @flagLines) . (@flagLines ? "\n" : ""));
    $C{replace_marked_block}->("$repo/include/constants/vars.h", "// KANTO_EVENTS_BEGIN", "// KANTO_EVENTS_END", $hdr . join("\n", @varLines) . (@varLines ? "\n" : ""));
    # trainers
    finish_trainers($hdr);
    # metatile labels
    {
        my @lines = map { sprintf("#define %-48s %s", "METATILE_${PFX}" . substr($_, length('METATILE_')), $frMetatile{$_}) } sort keys %metatilesUsed;
        $C{replace_marked_block}->("$repo/include/constants/metatile_labels.h", "// KANTO_EVENTS_BEGIN", "// KANTO_EVENTS_END",
            "// PS-100: pokefirered's metatile labels used by the imported Kanto scripts (the prefix re-pack keeps pokefirered's ids), generated by tools/kanto_import --events\n" . join("\n", @lines) . (@lines ? "\n" : ""));
    }
    # sprites
    use_engine_sprites(); # PS-107 round 2
    finish_sprites();
    # PS-104: Oak's speech graphics
    finish_oak_speech_graphics();
    # PS-105: multichoice lists, in-game trades, the engine's graphics (Pokémon League lighting palettes, the emoticon sheet)
    finish_multichoice();
    finish_trades();
    finish_engine_graphics();
    finish_teachy_tv_text(); # PS-107 round 2
    finish_credits_text(); # PS-115
    # summary
    my @sum;
    push @sum, "events: multichoice lists: " . scalar(keys %multichoiceUsed) . " MULTI_KANTO_* generated (src/data/kanto_multichoice.h); in-game trades: " . scalar(keys %tradesUsed) . " INGAME_TRADE_KANTO_* (src/data/kanto_ingame_trades.h); script_constants.tsv rows used: " . join(", ", sort keys %scriptConstsUsed);
    push @sum, "events: macro arguments normalised for our GAS: " . ($argsNormalized{expression} // 0) . " expressions lost their spaces, " . ($argsNormalized{comma} // 0) . " space-separated argument pairs got a comma";
    push @sum, "events: movement macros through constants.tsv: " . (join(", ", map { "$_->$macroAliased{$_}" } sort keys %macroAliased) || 'none') . "; map-local macros renamed: " . (join(", ", map { "$_->$localMacroRenamed{$_}" } sort keys %localMacroRenamed) || 'none');
    push @sum, "events: shared roots (shared_roots.tsv): " . scalar(@sharedRoots) . " labels imported without a map, e.g. " . join(", ", map { kanto_label($_) } grep { exists $label{$_} } @sharedRoots[0 .. ($#sharedRoots < 2 ? $#sharedRoots : 2)]);
    my %tot;
    for my $m (@$eventMaps) { my $c = $perMap{$m}{counts}; $tot{$_} += $c->{$_} for keys %$c }
    push @sum, sprintf("events: %d maps: %d NPCs, %d trainers, %d item balls, %d invisible objects, %d clones dropped; %d signs, %d hidden items, %d triggers; field objects kept as Emerald's: %s",
                       scalar(@$eventMaps), $tot{npc}, $tot{trainer}, $tot{item}, $tot{invisible}, $tot{clone}, $tot{sign}, $tot{hidden}, $tot{trigger},
                       join(", ", map { "$fieldObjectCounts{$_} $_" } sort keys %fieldObjectCounts) || 'none');
    my ($ownLabels, $sharedLabels) = (0, scalar(@shared));
    $ownLabels = scalar(grep { $label{$_}{scope} =~ /^map:(\w+)$/ && $isEventMap{$1} } keys %needed);
    push @sum, "events: scripts: $ownLabels map labels, $sharedLabels shared labels in data/scripts/kanto_shared.inc" . (@otherMaps ? " (" . scalar(@otherMaps) . " from maps outside the event import: " . join(", ", sort @otherMaps) . ")" : "");
    push @sum, "events: ids: " . scalar(grep { /^FLAG_/ } keys %flagsUsed) . " FLAG_KANTO_* and " . scalar(grep { /^VAR_/ } keys %varsUsed) . " VAR_KANTO_* (" . scalar(grep { /^FLAG_/ } @idAllocOrder) . " / " . scalar(grep { /^VAR_/ } @idAllocOrder) . " allocated in kanto_ids.tsv); through shared_ids.tsv: " . (join(", ", map { "$_->$sharedIdUsed{$_}" } sort keys %sharedIdUsed) || "none");
    push @sum, "events: specials: " . scalar(keys %specialsUsed) . " distinct called; same name here: " . join(", ", sort grep { !$specialsTable->{$_} && $ourSpecials{$_} } keys %specialsUsed) . "; through specials.tsv: " . join(", ", map { "$_->$specialsTable->{$_}{to}" } sort grep { $specialsTable->{$_} } keys %specialsUsed);
    push @sum, "events: stubs hit: " . (join(", ", map { my $s = $_; "$s <- " . join("/", sort keys %{$stubsUsed{$s}}) } sort keys %stubsUsed) || 'none');
    push @sum, "events: macro shims used: " . (join(", ", map { "$_ x$macrosShimmed{$_}" } sort keys %macrosShimmed) || 'none');
    push @sum, "events: trainers: " . scalar(keys %trainersUsed) . " TRAINER_KANTO_* (" . join(", ", sort keys %trainersUsed) . ")";
    push @sum, trainer_graphics_summary(); # PS-106
    push @sum, "events: sprites: " . scalar(keys %spritesUsed) . " OBJ_EVENT_GFX_KANTO_* (" . scalar(@spriteAllocOrder) . " allocated in kanto_sprites.tsv); metatile labels: " . scalar(keys %metatilesUsed);
    return @sum;
}

my (%rivalEntries, %moneyFactors); # PS-106 round 2: the entries announced by {RIVAL}; prize money factors written (factor => entries)
sub finish_trainers
{
    my ($hdr) = @_;
    my (@consts, @entries, @parties, %partyDone);
    my $base = $C{trainerKantoBase};
    # PS-104 (BUG-024): the rival's entries get an EMPTY name: battle_message.c announces a TRAINER_CLASS_RIVAL trainer whose
    # table name is empty by the {RIVAL} placeholder (the name chosen in Oak's speech, through the region table). A name in
    # trainers.tsv's rival_name row would be announced instead of the chosen one.
    my $rivalName = $trainersTable->{rival_name}{to} // '';
    for my $t (sort { $fr{trainers}{$a} <=> $fr{trainers}{$b} } keys %trainersUsed)
    {
        my $id = $fr{trainers}{$t};
        (my $rest = $t) =~ s/^TRAINER_//;
        my $ours = "TRAINER_${UPFX}_$rest";
        my $value = $base + $id;
        for my $special (qw(TRAINER_FRONTIER_BRAIN TRAINER_PLAYER TRAINER_SECRET_BASE TRAINER_LINK_OPPONENT)) { err("$ours = $value collides with $special (raise the Kanto trainer base)") if $C{specialTrainerIds}{$special} && $C{specialTrainerIds}{$special} == $value }
        err("$ours = $value is beyond MAX_TRAINERS_TOTAL ($C{maxTrainersTotal}): TRAINER_FLAG() has no flag for it") if $value >= $C{maxTrainersTotal};
        push @consts, sprintf("#define %-44s (TRAINER_KANTO_BASE + %d) // pokefirered %s", $ours, $id, $t);
        my $text = $frTrainer{$t} or do { err("trainer $t has no gTrainers entry in pokefirered"); next };
        my $where = "trainer $t";
        $text =~ s/\[\Q$t\E\]/[$ours]/;
        if ($text =~ /\.trainerClass\s*=\s*(\w+)/) { my $to = trainer_class_for($1, $where); $text =~ s/\.trainerClass\s*=\s*\w+/.trainerClass = $to/ } # PS-106
        if ($text =~ /\.trainerPic\s*=\s*(\w+)/) { my $to = trainer_pic_for($1, $where); $text =~ s/\.trainerPic\s*=\s*\w+/.trainerPic = $to/ }
        if ($text =~ /\.encounterMusic_gender\s*=\s*([^,\n]+)/) { for my $tok ($1 =~ /\b([A-Z][A-Z0-9_]*)\b/g) { err("$where: $tok is not defined here") unless $ourConstants{$tok} } }
        # PS-106 round 2: the rival's entries are pokefirered's RIVAL_EARLY / RIVAL_LATE / CHAMPION trainers drawn with a rival picture
        # (the Champion is the rival too: pokefirered announces the chosen name for all three classes); battle_message.c's
        # TrainerClassAnnouncesRival() must know the class we gave them, or the empty name would be printed as it is
        my ($frClass) = $frTrainer{$t} =~ /\.trainerClass\s*=\s*(\w+)/;
        if (($frClass // '') =~ /^TRAINER_CLASS_(RIVAL_EARLY|RIVAL_LATE|CHAMPION)$/ && $frTrainer{$t} =~ /\.trainerPic\s*=\s*TRAINER_PIC_(RIVAL_EARLY|RIVAL_LATE|CHAMPION_RIVAL)\b/)
        {
            my ($ourClass) = $text =~ /\.trainerClass\s*=\s*(\w+)/;
            err("$where: the rival's class $ourClass is not one battle_message.c announces by {RIVAL} (RIVAL, RIVAL_EARLY, RIVAL_LATE, CHAMPION)") unless ($ourClass // '') =~ /^TRAINER_CLASS_(RIVAL|RIVAL_EARLY|RIVAL_LATE|CHAMPION)$/;
            $text =~ s/\.trainerName\s*=\s*_\("[^"]*"\)/.trainerName = _("$rivalName")/;
            $rivalEntries{$ours} = 1;
        }
        # PS-106 round 2: FireRed's prize money for every Kanto trainer, also of a class shared with Emerald (Hoenn's entries have no
        # .moneyFactor and keep gTrainerMoneyTable's class value, battle_script_commands.c GetTrainerMoneyFactor)
        {
            my $m = defined $frClass ? ($frClassMoney{$frClass} // $frMoneyDefault) : undef;
            if (!defined $m) { err("$where: no prize money for pokefirered class " . ($frClass // '?')) }
            elsif ($m < 1 || $m > 255) { err("$where: prize money factor $m does not fit .moneyFactor (u8, 0 = the class table)") }
            elsif ($text !~ s/(\n(\s*)\.doubleBattle\s*=\s*[^,\n]+,)/$1\n$2.moneyFactor = $m,/) { err("$where: no .doubleBattle line to put .moneyFactor after") }
            else { $moneyFactors{$m}++ }
        }
        if ($text =~ /\.party\s*=\s*(\w+)\((sParty_\w+)\)/)
        {
            my ($kind, $party) = ($1, $2);
            my $p = $frParty{$party} or do { err("$where: party $party not found in pokefirered's trainer_parties.h"); next };
            (my $ourParty = $party) =~ s/^sParty_/sParty_${PFX}/;
            $text =~ s/\Q$party\E/$ourParty/;
            unless ($partyDone{$party}++)
            {
                my $pt = $p->{text};
                $pt =~ s/\Q$party\E/$ourParty/;
                for my $tok ($pt =~ /\b((?:SPECIES|MOVE|ITEM)_\w+)\b/g) { $tok = translate_token($tok, $where) if $tok =~ /^ITEM_(TM|HM)/; err("$where: $tok is not defined here") unless $our{species}{$tok} || $our{moves}{$tok} || $our{items}{$tok} }
                $pt =~ s/\b(ITEM_(?:TM|HM)\d\d)_\w+\b/$1/g;
                push @parties, $pt;
            }
        }
        for my $tok ($text =~ /\.items\s*=\s*\{([^}]*)\}/ ? ($1 =~ /\b(ITEM_\w+)\b/g) : ()) { err("$where: item $tok is not defined here") unless $our{items}{$tok} }
        $text =~ s/,\s*$//;
        push @entries, "    " . $text . ",";
    }
    $C{replace_marked_block}->("$repo/include/constants/opponents.h", "// KANTO_EVENTS_BEGIN", "// KANTO_EVENTS_END",
        $hdr . "// TRAINER_KANTO_* = TRAINER_KANTO_BASE + pokefirered's trainer id (stable by construction); flags through TRAINER_FLAG() (PS-070)\n" . join("\n", @consts) . (@consts ? "\n" : ""));
    my $gen = "// PS-100: generated by tools/kanto_import/kanto_import.pl --events from pokefirered's src/data/trainers.h (PS-106: FireRed's own\n// pictures TRAINER_PIC_KANTO_* and classes, src/data/trainer_graphics/kanto_front_pics.h, src/data/kanto_trainer_classes.h;\n// a tools/kanto_import/trainers.tsv row borrows an Emerald one instead). Included inside gTrainers[] (src/data/trainers.h). Do not edit.\n";
    $C{queue_write}->("$repo/src/data/kanto_trainers.h", $gen . join("\n", @entries) . (@entries ? "\n" : ""));
    $C{queue_write}->("$repo/src/data/kanto_trainer_parties.h", "// PS-100: generated by tools/kanto_import/kanto_import.pl --events from pokefirered's src/data/trainer_parties.h. Do not edit.\n" . join("\n\n", @parties) . (@parties ? "\n" : ""));
    finish_trainer_graphics(); # PS-106
}

# PS-106: pokefirered class / picture -> ours. A trainers.tsv row borrows an Emerald one; otherwise a class of the same name
# here is shared (YOUNGSTER, LASS, ...) and any other class is imported; every picture is imported (FireRed's art).
my (%picsImported, %classesImported, %classesShared, %tsvBorrowed);
sub trainer_class_for
{
    my ($c, $where) = @_;
    if (my $row = $trainersTable->{$c})
    {
        err("$where: trainers.tsv maps class $c to $row->{to}, which is not an Emerald TRAINER_CLASS_") unless $our{classes}{$row->{to}};
        $tsvBorrowed{$c} = $row->{to};
        return $row->{to};
    }
    if ($our{classes}{$c}) { $classesShared{$c}++; return $c }
    err("$where: class $c is not a pokefirered class") unless defined $frClassValue{$c};
    $classesImported{$c}++;
    return $c;
}
sub trainer_pic_for
{
    my ($p, $where) = @_;
    if (my $row = $trainersTable->{$p})
    {
        err("$where: trainers.tsv maps picture $p to $row->{to}, which is not an Emerald TRAINER_PIC_") unless $our{pics}{$row->{to}};
        $tsvBorrowed{$p} = $row->{to};
        return $row->{to};
    }
    err("$where: picture $p is not a pokefirered picture") unless defined $frPicValue{$p};
    $picsImported{$p}++;
    (my $rest = $p) =~ s/^TRAINER_PIC_//;
    return "TRAINER_PIC_${UPFX}_$rest";
}
# CamelCase of a pokefirered symbol's tail: gTrainerFrontPic_RivalEarly -> RivalEarly
sub frlg_sym_tail { my $s = shift; $s =~ s/^g\w+?_//; return $s }
sub finish_trainer_graphics
{
    # pictures: constants, picture / palette copies, the four tables' entries
    my (@picConsts, @gfx, @anims, @animEntries, @coords, @sprites, @pals, %written);
    my $n = $ourPicNext;
    for my $p (sort { $frPicValue{$a} <=> $frPicValue{$b} } keys %picsImported)
    {
        (my $rest = $p) =~ s/^TRAINER_PIC_//;
        my $ours = "TRAINER_PIC_${UPFX}_$rest";
        my $where = "picture $p";
        my ($gfxSym, $png) = @{$frPicGfx{$p} // []};
        my ($palSym, $pal) = @{$frPicPal{$p} // []};
        unless ($gfxSym && $png && -f "$frlg/$png") { err("$where: no front picture in pokefirered (gTrainerFrontPicTable / src/data/graphics/trainers.h)"); next }
        unless ($palSym && $pal && -f "$frlg/$pal") { err("$where: no palette in pokefirered (gTrainerFrontPicPaletteTable / src/data/graphics/trainers.h)"); next }
        err("$where: pokefirered's sprite size $frPicSize{$p} is not TRAINER_PIC_SIZE (0x800)") unless ($frPicSize{$p} // '') =~ /^(0x800|2048|TRAINER_PIC_SIZE)$/i;
        my ($w, $h) = png_size("$frlg/$png");
        err("$where: $png is ${w}x$h, a trainer front picture is 64x64") unless $w == 64 && $h == 64;
        err("$where: pokefirered's front animation is not the one-frame sAnim_GeneralFrame0") unless $frPicAnimOk{$p};
        my $c = $frPicCoords{$p} or do { err("$where: no gTrainerFrontPicCoords entry in pokefirered"); next };
        my $tail = 'Kanto' . frlg_sym_tail($gfxSym);
        my $base = basename($png, '.png');            # rival_early_front_pic
        my $palBase = basename($pal);                 # rival_early.pal
        for my $f (["$TRAINER_GFX_DIR/$base.png", slurp_raw("$frlg/$png")], ["$TRAINER_GFX_DIR/$palBase", do { my $x = slurp("$frlg/$pal"); $x =~ s/\n/\r\n/g; $x }]) # JASC-PAL files are CRLF in both repositories
        {
            err("$where: $f->[0] is written twice") if $written{$f->[0]}++;
            $C{queue_write}->("$repo/$f->[0]", $f->[1]);
        }
        push @picConsts, sprintf("#define %-36s %3d // pokefirered %s", $ours, $n++, $p);
        push @gfx, "static const u32 sTrainerFrontPic_${tail}[] = INCGFX_U32(\"$TRAINER_GFX_DIR/$base.png\", \".4bpp.lz\");",
                   "static const u32 sTrainerPalette_${tail}[] = INCGFX_U32(\"$TRAINER_GFX_DIR/$palBase\", \".gbapal.lz\");";
        push @anims, "static const union AnimCmd *const sAnims_${tail}[] =\n{\n    sAnim_GeneralFrame0,\n};";
        push @coords, "    [$ours] = {.size = $c->[0], .y_offset = $c->[1]},";
        push @sprites, "    TRAINER_SPRITE(${UPFX}_$rest, sTrainerFrontPic_${tail}, TRAINER_PIC_SIZE),";
        push @pals, "    TRAINER_PAL(${UPFX}_$rest, sTrainerPalette_${tail}),";
        push @animEntries, "    [$ours] = sAnims_${tail},";
    }
    err("TRAINER_PIC_ count $n does not fit struct Trainer.trainerPic (u8)") if $n > 256;
    push @picConsts, sprintf("#define %-36s %3d", 'TRAINER_PICS_COUNT', $n);
    my $genNote = "// PS-106: generated by tools/kanto_import/kanto_import.pl --events (FireRed's front pictures of the Kanto trainers). Do not edit.\n";
    $C{replace_marked_block}->("$repo/include/constants/trainers.h", $TRAINER_PICS_BEGIN, $TRAINER_PICS_END, $genNote . join("\n", @picConsts) . "\n");
    my $macro = sub { my ($name, @lines) = @_; return "#define $name" . (@lines ? " \\\n" . join(" \\\n", @lines) : "") . "\n" };
    $C{queue_write}->("$repo/src/data/trainer_graphics/kanto_front_pics.h",
        "// PS-106: generated by tools/kanto_import/kanto_import.pl --events from pokefirered's src/data/trainer_graphics/front_pic_tables.h,\n"
      . "// front_pic_anims.h and src/data/graphics/trainers.h: the front pictures of the Kanto trainers (TRAINER_PIC_KANTO_*, appended after\n"
      . "// Emerald's in include/constants/trainers.h), copied to $TRAINER_GFX_DIR/. Included by front_pic_anims.h (src/data.c);\n"
      . "// the KANTO_TRAINER_FRONT_PIC_* lists close Emerald's four tables, indexed by picture. Do not edit.\n\n"
      . join("\n", @gfx) . (@gfx ? "\n\n" : "")
      . join("\n\n", @anims) . (@anims ? "\n\n" : "")
      . $macro->('KANTO_TRAINER_FRONT_PIC_ANIMS', @animEntries) . "\n"
      . $macro->('KANTO_TRAINER_FRONT_PIC_COORDS', @coords) . "\n"
      . $macro->('KANTO_TRAINER_FRONT_PIC_SPRITES', @sprites) . "\n"
      . $macro->('KANTO_TRAINER_FRONT_PIC_PALETTES', @pals));
    # classes: constants, names, prize money
    my (@classConsts, @names, @money);
    $n = $ourClassNext;
    for my $c (sort { $frClassValue{$a} <=> $frClassValue{$b} } keys %classesImported)
    {
        my $where = "class $c";
        my $name = $frClassName{$c};
        unless (defined $name) { err("$where: no gTrainerClassNames entry in pokefirered"); $name = '' }
        (my $plain = $name) =~ s/\{\w+\}/X/g;
        err("$where: name \"$name\" is longer than the 12 characters of gTrainerClassNames[][13]") if length($plain) > 12;
        push @classConsts, sprintf("#define %-28s 0x%02x // pokefirered %s", $c, $n++, $c);
        push @names, "    [$c] = _(\"$name\"),";
        # a class missing from pokefirered's money table gets its default entry, as there
        my $m = $frClassMoney{$c} // $frMoneyDefault;
        err("$where: no prize money in pokefirered's gTrainerMoneyTable and no default") unless defined $m;
        push @money, "    {$c, " . ($m // 0) . "},";
    }
    err("TRAINER_CLASS_ count $n does not fit struct Trainer.trainerClass (u8, 0xFF ends gTrainerMoneyTable)") if $n > 0xFF;
    push @classConsts, sprintf("#define %-28s 0x%02x", 'TRAINER_CLASSES_COUNT', $n);
    $genNote = "// PS-106: generated by tools/kanto_import/kanto_import.pl --events (FireRed's classes without an Emerald twin). Do not edit.\n";
    $C{replace_marked_block}->("$repo/include/constants/trainers.h", $TRAINER_CLASSES_BEGIN, $TRAINER_CLASSES_END, $genNote . join("\n", @classConsts) . "\n");
    $C{queue_write}->("$repo/src/data/kanto_trainer_classes.h",
        "// PS-106: generated by tools/kanto_import/kanto_import.pl --events from pokefirered's src/data/text/trainer_class_names.h and\n"
      . "// gTrainerMoneyTable (src/battle_main.c): the Kanto trainer classes without an Emerald twin (TRAINER_CLASS_*, appended after\n"
      . "// Emerald's in include/constants/trainers.h). KANTO_TRAINER_CLASS_NAMES closes gTrainerClassNames[] (src/data/text/trainer_class_names.h),\n"
      . "// KANTO_TRAINER_MONEY goes before the 0xFF end of gTrainerMoneyTable[] (src/battle_main.c). Do not edit.\n"
      . "#ifndef GUARD_KANTO_TRAINER_CLASSES_H\n#define GUARD_KANTO_TRAINER_CLASSES_H\n\n"
      . $macro->('KANTO_TRAINER_CLASS_NAMES', @names) . "\n"
      . $macro->('KANTO_TRAINER_MONEY', @money) . "\n"
      . "#endif // GUARD_KANTO_TRAINER_CLASSES_H\n");
}
# PS-106: the summary lines of the trainer picture / class import
sub trainer_graphics_summary
{
    my @sum;
    push @sum, "events: trainer pictures: " . scalar(keys %picsImported) . " TRAINER_PIC_KANTO_* imported from pokefirered (" . join(", ", map { s/^TRAINER_PIC_//r } sort { $frPicValue{$a} <=> $frPicValue{$b} } keys %picsImported) . ")";
    push @sum, "events: trainer classes: " . scalar(keys %classesImported) . " imported (" . join(", ", map { s/^TRAINER_CLASS_//r . " \"$frClassName{$_}\" " . ($frClassMoney{$_} // $frMoneyDefault) } sort { $frClassValue{$a} <=> $frClassValue{$b} } keys %classesImported) . "); "
             . scalar(keys %classesShared) . " shared with Emerald (" . join(", ", map { my $c = $_; my $d = ($frClassName{$c} // '') ne ($ourClassName{$c} // '') ? " [FRLG \"$frClassName{$c}\", here \"$ourClassName{$c}\"]" : ''; s/^TRAINER_CLASS_//r . $d } sort keys %classesShared) . ")";
    push @sum, "events: rival entries announced by {RIVAL} (empty name): " . scalar(keys %rivalEntries) . " (" . join(", ", map { s/^TRAINER_KANTO_//r } sort keys %rivalEntries) . ")";
    push @sum, "events: .moneyFactor (FireRed's prize money) on every Kanto trainer: " . join(", ", map { "$_ x$moneyFactors{$_}" } sort { $a <=> $b } keys %moneyFactors);
    push @sum, "events: trainers.tsv stand-ins still borrowed: " . (join(", ", map { "$_->$tsvBorrowed{$_}" } sort keys %tsvBorrowed) || 'none');
    return @sum;
}

# pokefirered sprites -> OBJ_EVENT_GFX_KANTO_*: png copies, pic tables, graphics infos, pointer table entries
my %PAL_TAG = (
    OBJ_EVENT_PAL_TAG_NPC_BLUE => 'OBJ_EVENT_PAL_TAG_KANTO_NPC_BLUE', OBJ_EVENT_PAL_TAG_NPC_PINK => 'OBJ_EVENT_PAL_TAG_KANTO_NPC_PINK',
    OBJ_EVENT_PAL_TAG_NPC_GREEN => 'OBJ_EVENT_PAL_TAG_KANTO_NPC_GREEN', OBJ_EVENT_PAL_TAG_NPC_WHITE => 'OBJ_EVENT_PAL_TAG_KANTO_NPC_WHITE',
    OBJ_EVENT_PAL_TAG_NPC_BLUE_REFLECTION => 'OBJ_EVENT_PAL_TAG_KANTO_NPC_BLUE_REFLECTION', OBJ_EVENT_PAL_TAG_NPC_PINK_REFLECTION => 'OBJ_EVENT_PAL_TAG_KANTO_NPC_PINK_REFLECTION',
    OBJ_EVENT_PAL_TAG_NPC_GREEN_REFLECTION => 'OBJ_EVENT_PAL_TAG_KANTO_NPC_GREEN_REFLECTION', OBJ_EVENT_PAL_TAG_NPC_WHITE_REFLECTION => 'OBJ_EVENT_PAL_TAG_KANTO_NPC_WHITE_REFLECTION',
    OBJ_EVENT_PAL_TAG_SS_ANNE => 'OBJ_EVENT_PAL_TAG_SS_ANNE', OBJ_EVENT_PAL_TAG_SEAGALLOP => 'OBJ_EVENT_PAL_TAG_KANTO_SEAGALLOP', OBJ_EVENT_PAL_TAG_METEORITE => 'OBJ_EVENT_PAL_TAG_KANTO_METEORITE',
    OBJ_EVENT_PAL_TAG_NONE => 'OBJ_EVENT_PAL_TAG_NONE',
    # PS-116: Red's and Leaf's sprites (@ENGINE_SPRITES): pokefirered's player palette (one for both) and its bridge reflection
    OBJ_EVENT_PAL_TAG_PLAYER_RED => 'OBJ_EVENT_PAL_TAG_KANTO_PLAYER', OBJ_EVENT_PAL_TAG_PLAYER_GREEN => 'OBJ_EVENT_PAL_TAG_KANTO_PLAYER',
    OBJ_EVENT_PAL_TAG_BRIDGE_REFLECTION => 'OBJ_EVENT_PAL_TAG_KANTO_BRIDGE_REFLECTION',
);
# the palettes those tags name (copied every run; the table entries are hand-written in event_object_movement.c)
my @KANTO_PALETTES = qw(npc_blue npc_pink npc_green npc_white npc_blue_reflection npc_pink_reflection npc_green_reflection npc_white_reflection seagallop meteorite
                        player player_reflection bridge_reflection); # PS-116: Red / Leaf (OBJ_EVENT_PAL_TAG_KANTO_PLAYER, its reflection, the bridge reflection)
my %ANIMS = (sAnimTable_Standard => 1, sAnimTable_Inanimate => 1, sAnimTable_Nurse => 1, sAnimTable_HoOh => 1, sAnimTable_RockSmashRock => 'sAnimTable_BreakableRock', sAnimTable_CutTree => 'sAnimTable_CuttableTree',
    # PS-116: Red's / Leaf's tables. Walking, surfing, the field move and fishing use Emerald's frame numbers, running does not
    # (pokefirered's run frames are laid out differently: sAnimTable_KantoPlayerNormal, src/data/object_events/object_event_anims.h)
    sAnimTable_RedGreenNormal => 'sAnimTable_KantoPlayerNormal', sAnimTable_RedGreenSurf => 'sAnimTable_Surfing',
    sAnimTable_RedGreenFieldMove => 'sAnimTable_FieldMove', sAnimTable_RedGreenFish => 'sAnimTable_Fishing');
# PS-116: graphics ids that draw a pokefirered sprite with another graphics info (another animation table). FireRed has one
# bike: the Acro Bike state rides it with an animation table that keeps the Acro Bike's tricks inside its nine frames
# (sAnimTable_KantoAcroBike); an id of its own keeps the player's state readable from the graphics id (field_player_avatar.c).
my %SPRITE_VARIANTS = (
    OBJ_EVENT_GFX_KANTO_RED_ACRO_BIKE   => { from => 'OBJ_EVENT_GFX_RED_BIKE',   info => 'RedAcroBike',   anims => 'sAnimTable_KantoAcroBike' },
    OBJ_EVENT_GFX_KANTO_GREEN_ACRO_BIKE => { from => 'OBJ_EVENT_GFX_GREEN_BIKE', info => 'GreenAcroBike', anims => 'sAnimTable_KantoAcroBike' },
);
sub finish_sprites
{
    my (@gfxLines, @picDecls, @picTables, @infos, @infoDecls, @pointers);
    # allocation
    my $next = 0;
    for (values %spriteAlloc) { $next = $_ + 1 if $_ + 1 > $next }
    for my $s (sort keys %spritesUsed) { next if exists $spriteAlloc{$s}; $spriteAlloc{$s} = $next++; push @spriteAllocOrder, $s }
    {
        my $t = "# PS-100: OBJ_EVENT_GFX_KANTO_* indices (OBJ_EVENT_GFX_KANTO_FIRST + n), allocated by tools/kanto_import/kanto_import.pl --events.\n# Append-only: a sprite keeps its id forever (saves hold graphics ids). Never edit by hand.\n";
        $t .= "$_\t$spriteAlloc{$_}\n" for @spriteAllocOrder;
        $C{queue_write}->("$toolDir/kanto_sprites.tsv", $t);
    }
    my $count = $next; # one past the highest allocated index
    push @gfxLines, map { sprintf("#define %-44s (OBJ_EVENT_GFX_KANTO_FIRST + %d)%s", $_, $spriteAlloc{$_}, $spritesUsed{$_} ? "" : " // allocated by an earlier run, not used by the current map list") } @spriteAllocOrder;
    push @gfxLines, sprintf("#define %-44s %d", "OBJ_EVENT_GFX_KANTO_COUNT", $count);
    $C{replace_marked_block}->("$repo/include/constants/event_objects.h", "// KANTO_EVENTS_BEGIN", "// KANTO_EVENTS_END", join("\n", @gfxLines) . "\n");
    # palettes (always, the hand-written table in event_object_movement.c references them)
    for my $p (@KANTO_PALETTES)
    {
        my $src = "$frlg/graphics/object_events/palettes/$p.pal";
        unless (-f $src) { err("pokefirered palette $p.pal is missing"); next }
        my $text = slurp($src); $text =~ s/\n/\r\n/g; # JASC-PAL files are CRLF in both repositories
        $C{queue_write}->("$repo/graphics/object_events/palettes/kanto_$p.pal", $text);
        my $sym = 'gObjectEventPal_' . $PFX . join('', map { ucfirst } split /_/, $p);
        push @picDecls, "const u16 ${sym}[] = INCGFX_U16(\"graphics/object_events/palettes/kanto_$p.pal\", \".gbapal\");";
    }
    my (%infoDone, %picDeclared, %picTableDone); # PS-105: two graphics infos may share a picture or a pic table (pokefirered's OldWoman sheet): each is emitted once
    for my $ours (sort { $spriteAlloc{$a} <=> $spriteAlloc{$b} } grep { $spritesUsed{$_} } keys %spriteAlloc)
    {
        my $frg = $spritesUsed{$ours};
        my $infoSym = $frGfxInfo{$frg};
        my $info = $frInfo{$infoSym} or do { err("sprite $frg: $infoSym is not in pokefirered's object_event_graphics_info.h"); next };
        my $variant = $SPRITE_VARIANTS{$ours}; # PS-116
        (my $ourInfo = $infoSym) =~ s/^gObjectEventGraphicsInfo_/gObjectEventGraphicsInfo_$PFX/;
        $ourInfo = "gObjectEventGraphicsInfo_$PFX$variant->{info}" if $variant;
        push @pointers, sprintf("    [%-44s = &%s,", "$ours]", $ourInfo);
        next if $infoDone{$ourInfo}++;
        push @infoDecls, "extern const struct ObjectEventGraphicsInfo $ourInfo;";
        my $where = "sprite $frg";
        my $picTable = $info->{images} // '';
        my $frames = $frPicTable{$picTable} or do { err("$where: pic table $picTable not found"); next };
        (my $ourPicTable = $picTable) =~ s/^sPicTable_/sPicTable_$PFX/;
        my (%pics, @entries);
        for my $e (@$frames)
        {
            if ($e =~ /^overworld_frame\((gObjectEventPic_\w+),\s*(\d+),\s*(\d+),\s*(\d+)\),?$/)
            {
                my ($pic, $w, $h, $n) = ($1, $2, $3, $4);
                $pics{$pic} = [$w, $h];
                (my $p = $pic) =~ s/^gObjectEventPic_/gObjectEventPic_$PFX/;
                push @entries, "    overworld_frame($p, $w, $h, $n),";
            }
            elsif ($e =~ /^obj_frame_tiles\((gObjectEventPic_\w+)\),?$/)
            {
                my $pic = $1;
                $pics{$pic} //= undef;
                (my $p = $pic) =~ s/^gObjectEventPic_/gObjectEventPic_$PFX/;
                push @entries, "    obj_frame_tiles($p),";
            }
            else { err("$where: pic table entry '$e' not understood") }
        }
        for my $pic (sort keys %pics)
        {
            my $path = $frPicPath{$pic} or do { err("$where: $pic has no INCBIN in pokefirered's object_event_graphics.h"); next };
            my $src = "$frlg/$path.png";
            unless (-f $src) { err("$where: $src is missing"); next }
            (my $rel = $path) =~ s{^graphics/object_events/pics/}{};
            my $dst = "graphics/object_events/pics/kanto/$rel.png";
            $C{queue_write}->("$repo/$dst", slurp_raw($src));
            my $opts = $frPngOpts{"$path"};
            if (!defined $opts && $pics{$pic} && @$frames > 1)
            {
                # PS-105: a sheet without a gbagfx rule in pokefirered is converted plainly there; the frame size of its pic
                # table only names a grid when the picture is a whole number of such frames (the Seagallop ferry's table
                # addresses its 64x64 picture as one "4x16-tile frame": -mwidth 4 would make gbagfx reject the 8-tile-wide sheet)
                my ($pw, $ph) = png_size($src);
                $opts = "-mwidth $pics{$pic}[0] -mheight $pics{$pic}[1]" if $pw % ($pics{$pic}[0] * 8) == 0 && $ph % ($pics{$pic}[1] * 8) == 0;
            }
            (my $ourPic = $pic) =~ s/^gObjectEventPic_/gObjectEventPic_$PFX/;
            push @picDecls, "const u32 ${ourPic}[] = INCGFX_U32(\"$dst\", \".4bpp\"" . (defined $opts ? ", \"$opts\"" : "") . ");" unless $picDeclared{$ourPic}++;
        }
        push @picTables, "static const struct SpriteFrameImage ${ourPicTable}[] = {\n" . join("\n", @entries) . "\n};" unless $picTableDone{$ourPicTable}++;
        my $palTag = $PAL_TAG{$info->{paletteTag} // ''} or err("$where: palette tag $info->{paletteTag} has no Kanto palette here (player palettes are not imported)");
        my $reflTag = $PAL_TAG{$info->{reflectionPaletteTag} // ''} or err("$where: reflection palette tag $info->{reflectionPaletteTag} unknown");
        my $anims = $info->{anims} // ''; my $ourAnims = $ANIMS{$anims}; $ourAnims = $anims if defined $ourAnims && $ourAnims eq '1';
        $ourAnims = $variant->{anims} if $variant; # PS-116
        err("$where: animation table $anims has no twin here") unless $ourAnims;
        my $oam = $info->{oam} // ''; err("$where: $oam is not a base OAM here") unless $oam =~ /^&gObjectEventBaseOam_(8x8|16x16|16x32|32x16|32x32|64x64)$/; # 32x16: ported for pokefirered's Town Map (PS-100)
        (my $sub = $info->{subspriteTables} // '') =~ s/^gObjectEventSpriteOamTables_/sOamTables_/; err("$where: subsprite table $info->{subspriteTables} has no twin here") unless $sub =~ /^sOamTables_(16x16|16x32|32x32|64x64|128x64)$/;
        for my $k (qw(tileTag size width height paletteSlot shadowSize inanimate disableReflectionPaletteLoad tracks)) { err("$where: field $k missing") unless defined $info->{$k} }
        push @infos, join("\n",
            "const struct ObjectEventGraphicsInfo $ourInfo = { // pokefirered $infoSym" . ($variant ? " with $variant->{anims} (PS-116)" : ""),
            "    .tileTag = $info->{tileTag},",
            "    .paletteTag = " . ($palTag // 'OBJ_EVENT_PAL_TAG_NONE') . ",",
            "    .reflectionPaletteTag = " . ($reflTag // 'OBJ_EVENT_PAL_TAG_NONE') . ",",
            "    .size = $info->{size},",
            "    .width = $info->{width},",
            "    .height = $info->{height},",
            "    .paletteSlot = $info->{paletteSlot},",
            "    .shadowSize = $info->{shadowSize},",
            "    .inanimate = $info->{inanimate},",
            "    .disableReflectionPaletteLoad = $info->{disableReflectionPaletteLoad},",
            "    .tracks = $info->{tracks},",
            "    .oam = $oam,",
            "    .subspriteTables = $sub,",
            "    .anims = " . ($ourAnims // $anims) . ",",
            "    .images = $ourPicTable,",
            "    .affineAnims = gDummySpriteAffineAnimTable,",
            "};");
    }
    my $gen = "// PS-100: generated by tools/kanto_import/kanto_import.pl --events from pokefirered's src/data/object_events (sprites of the imported\n// Kanto maps, pictures copied to graphics/object_events/pics/kanto, pokefirered's NPC palettes as kanto_npc_*.pal). Do not edit.\n";
    $C{queue_write}->("$repo/src/data/object_events/kanto/graphics.h", $gen . join("\n", @picDecls) . "\n");
    $C{queue_write}->("$repo/src/data/object_events/kanto/pic_tables.h", $gen . join("\n\n", @picTables) . "\n");
    $C{queue_write}->("$repo/src/data/object_events/kanto/graphics_info.h", $gen . join("\n\n", @infos) . "\n");
    $C{queue_write}->("$repo/src/data/object_events/kanto/graphics_info_pointers.h", $gen . "// Entries of gObjectEventGraphicsInfoPointers[] (src/data/object_events/object_event_graphics_info_pointers.h includes this inside the array)\n" . join("\n", @pointers) . "\n");
    $C{queue_write}->("$repo/src/data/object_events/kanto/graphics_info_decls.h", $gen . "// Declarations for the pointer table (the infos themselves are defined after it, like Emerald's)\n" . join("\n", @infoDecls) . "\n");
}

# PS-104: pokefirered's graphics/oak_speech pictures for src/kanto_oak_speech.c (the Kanto new-game intro), copied byte for
# byte into graphics/kanto_oak_speech/ (the build converts them like any other picture: INCGFX in the C file). Red's and
# Leaf's pictures are not copied: the player is drawn with a trainer pic (card PS-104; since PS-116 the start region's player
# look, TRAINER_PIC_RED / TRAINER_PIC_LEAF for Kanto, which Emerald already has). The controls
# guide tilemaps are not copied either (the GBA button pages are dropped).
my @OAK_SPEECH_FILES = (
    [ 'oak/pic.png',                 'oak.png' ],           # Oak, 64x96 8bpp (BG2)
    [ 'oak/pal.pal',                 'oak.pal' ],           # 32 colours, BG palettes 6-7
    [ 'rival/pic.png',               'rival.png' ],         # the rival, 64x96 8bpp
    [ 'rival/pal.pal',               'rival.pal' ],
    [ 'platform.png',                'platform.png' ],      # the three 32x32 platform sprites
    [ 'platform.pal',                'platform.pal' ],
    [ 'oak_speech_bg.png',           'bg.png' ],            # the speech's 10 background tiles ...
    [ 'oak_speech_bg.bin',           'bg.bin' ],            # ... and its 32x20 tilemap
    [ 'bg_tiles.png',                'intro_tiles.png' ],   # the "world intro" pages' tiles (4 palettes)
    [ 'pikachu_intro/tilemap.bin',   'intro_tilemap.bin' ], # their 30x18 tilemap
    [ 'pikachu_intro/body.png',      'pikachu_body.png' ],  # the Pikachu of those pages
    [ 'pikachu_intro/ears.png',      'pikachu_ears.png' ],
    [ 'pikachu_intro/eyes.png',      'pikachu_eyes.png' ],
    [ 'pikachu_intro/pikachu.pal',   'pikachu.pal' ],
);
sub finish_oak_speech_graphics
{
    for my $f (@OAK_SPEECH_FILES)
    {
        my $src = "$frlg/graphics/oak_speech/$f->[0]";
        unless (-f $src) { err("pokefirered graphics/oak_speech/$f->[0] is missing"); next }
        $C{queue_write}->("$repo/graphics/kanto_oak_speech/$f->[1]", slurp_raw($src));
    }
}

# PS-105: pokefirered's multichoice lists the imported scripts use (MULTICHOICE_X -> MULTI_KANTO_X): the list
# [MULTICHOICE_X] = MULTICHOICE(sMultichoiceList_Y) and its texts (src/strings.c gText_Z = _("...")) become
# src/data/kanto_multichoice.h (texts and lists) + kanto_multichoice_table.h (the sMultichoiceLists[] entries) and
# MULTI_KANTO_X constants after Emerald's lists (MULTI_KANTO_FIRST, constants/script_menu.h).
sub finish_multichoice
{
    my (@consts, @texts, @lists, @table, %textDone, %listDone); # a list several MULTICHOICE_* ids share (pokefirered's sMultichoiceList_Exit) is emitted once
    my $n = 0;
    for my $mc (sort keys %multichoiceUsed)
    {
        my $listSym = $frMultiList{$mc} or next; # reported by translate_token
        my $items = $frMultiItems{$listSym} or do { err("multichoice $mc: $listSym is not defined in pokefirered's src/script_menu.c"); next };
        (my $rest = $mc) =~ s/^MULTICHOICE_//;
        (my $ourList = $listSym) =~ s/^sMultichoiceList_/s${PFX}MultichoiceList_/;
        push @consts, sprintf("#define %-46s (MULTI_%s_FIRST + %d) // pokefirered %s", "MULTI_${UPFX}_$rest", $UPFX, $n++, $mc);
        my @entries;
        for my $sym (@$items)
        {
            my $text = $frCString{$sym};
            unless (defined $text) { err("multichoice $mc: $sym has no _(\"...\") definition in pokefirered's src/strings.c"); next }
            (my $ourText = $sym) =~ s/^g/s${PFX}/; # gText_Yes -> sKantoText_Yes, gOtherText_Exit -> sKantoOtherText_Exit
            push @texts, "static const u8 ${ourText}[] = _(\"" . translate_string($text, "multichoice $mc ($sym)") . "\"); // pokefirered $sym" unless $textDone{$sym}++;
            push @entries, "    {$ourText},";
        }
        push @lists, "static const struct MenuAction ${ourList}[] = // pokefirered $listSym ($mc)\n{\n" . join("\n", @entries) . "\n};" unless $listDone{$ourList}++;
        push @table, sprintf("    [%-46s = MULTICHOICE(%s),", "MULTI_${UPFX}_$rest]", $ourList);
    }
    push @consts, sprintf("#define %-46s %d", "MULTI_${UPFX}_COUNT", $n);
    my $gen = "// PS-105: generated by tools/kanto_import/kanto_import.pl --events from pokefirered's src/script_menu.c multichoice lists and the\n"
            . "// src/strings.c texts they name (the lists the imported Kanto scripts use). Do not edit.\n";
    $C{replace_marked_block}->("$repo/include/constants/script_menu.h", "// KANTO_EVENTS_BEGIN", "// KANTO_EVENTS_END",
        $gen . "// MULTI_KANTO_* = pokefirered's MULTICHOICE_* lists used by the imported Kanto scripts, numbered after Emerald's (MULTI_KANTO_FIRST)\n" . join("\n", @consts) . "\n");
    $C{queue_write}->("$repo/src/data/kanto_multichoice.h", $gen . "// Included by src/data/script_menu.h before sMultichoiceLists[].\n" . join("\n", @texts) . "\n\n" . join("\n\n", @lists) . "\n");
    $C{queue_write}->("$repo/src/data/kanto_multichoice_table.h", $gen . "// Entries of sMultichoiceLists[] (src/data/script_menu.h includes this inside the array)\n" . join("\n", @table) . "\n");
}

# PS-105: pokefirered's in-game trades the imported scripts use (INGAME_TRADE_X -> INGAME_TRADE_KANTO_X): FireRed's entries of
# src/data/ingame_trades.h appended to Emerald's sIngameTrades[] (src/data/trade.h includes kanto_ingame_trades.h inside the
# array; Hoenn's indices never move) after INGAME_TRADE_KANTO_FIRST, their mail after Emerald's (INGAME_TRADE_KANTO_MAIL_FIRST).
sub finish_trades
{
    my (@consts, @entries, @mail);
    my $n = 0;
    my $ec = defines("$repo/include/constants/easy_chat.h", 'EC_');
    for my $t (grep { $tradesUsed{$_} } @frTradeOrder)
    {
        (my $rest = $t) =~ s/^INGAME_TRADE_//;
        my $ours = "INGAME_TRADE_${UPFX}_$rest";
        my $where = "trade $t";
        push @consts, sprintf("#define %-40s (INGAME_TRADE_%s_FIRST + %d) // pokefirered %s", $ours, $UPFX, $n++, $t);
        my $body = $frTrade{$t};
        for my $tok ($body =~ /\b((?:SPECIES|ITEM)_\w+)\b/g) { err("$where: $tok is not defined here") unless $our{species}{$tok} || $our{items}{$tok} }
        {
            (my $code = $body) =~ s/_\("(?:[^"\\]|\\.)*"\)//g; # the nicknames and OT names are text, not constants
            for my $tok ($code =~ /\b([A-Z][A-Z0-9_]*)\b/g) { next if $tok =~ /^(?:SPECIES|ITEM)_/ || $ourConstants{$tok}; err("$where: $tok is not defined here") }
        }
        $body =~ s/_\("((?:[^"\\]|\\.)*)"\)/'_("' . translate_string($1, $where) . '")'/ge;
        $body =~ s/\.mailNum\s*=\s*(\d+)/$1 == 255 ? ".mailNum = 255" : ".mailNum = INGAME_TRADE_${UPFX}_MAIL_FIRST + $1"/e;
        $body =~ s/^\s+//; $body =~ s/\s+$//; $body =~ s/\n\s*/\n        /g;
        push @entries, "    [$ours] = // pokefirered $t\n    {\n        $body\n    },";
    }
    for my $row (@frTradeMail)
    {
        for my $w (@$row) { my $ok = $w =~ /^EC_POKEMON(?:_NATIONAL)?\((\w+)\)$/ ? $our{species}{"SPECIES_$1"} : $ec->{$w}; err("trade mail: $w is not an easy chat word here") unless $ok }
        push @mail, "    { " . join(", ", @$row) . " },";
    }
    my $gen = "// PS-105: generated by tools/kanto_import/kanto_import.pl --events from pokefirered's src/data/ingame_trades.h (FireRed's branch of its\n"
            . "// FIRERED / LEAFGREEN conditionals), for the in-game trades the imported Kanto scripts use. Do not edit.\n";
    $C{replace_marked_block}->("$repo/include/constants/trade.h", "// KANTO_EVENTS_BEGIN", "// KANTO_EVENTS_END",
        $gen . "// INGAME_TRADE_KANTO_* = pokefirered's trades, appended to sIngameTrades[] after Emerald's (INGAME_TRADE_KANTO_FIRST)\n" . join("\n", @consts) . (@consts ? "\n" : ""));
    $C{queue_write}->("$repo/src/data/kanto_ingame_trades.h", $gen . "// Entries of sIngameTrades[] (src/data/trade.h includes this inside the array)\n" . join("\n", @entries) . (@entries ? "\n" : ""));
    $C{queue_write}->("$repo/src/data/kanto_ingame_trade_mail.h", $gen . "// Rows of sIngameTradeMail[] (src/data/trade.h includes this inside the array; .mailNum = INGAME_TRADE_KANTO_MAIL_FIRST + row)\n" . join("\n", @mail) . (@mail ? "\n" : ""));
}

# PS-105: pokefirered graphics the engine ports in src/ use: the Pokémon League lighting palettes (DoPokemonLeagueLightingEffect,
# src/kanto_specials.c) and the emoticon sheet (FLDEFF_SMILEY_FACE_ICON, src/trainer_see.c); PS-106 / PS-107 added theirs. Copied every run.
my @ENGINE_GRAPHICS = (
    (map { [ "graphics/field_specials/elite_four_lighting_$_.pal", "graphics/kanto_field_specials/elite_four_lighting_$_.pal" ] } 0 .. 11),
    (map { [ "graphics/field_specials/champion_room_lighting_$_.pal", "graphics/kanto_field_specials/champion_room_lighting_$_.pal" ] } 0 .. 8),
    [ 'graphics/misc/emoticons.png', 'graphics/field_effects/pics/kanto_emoticons.png' ],
    # PS-106 round 2: the mugshot banner palettes of the Kanto Elite Four / Champion battle transitions (src/battle_transition.c)
    (map { [ "graphics/battle_transitions/${_}_bg.pal", "graphics/kanto_field_specials/mugshot_${_}_bg.pal" ] } qw(lorelei bruno agatha lance blue)),
    # PS-107: the cutscenes. The Viridian old man's back picture and palette for his catch demo (TRAINER_BACK_PIC_KANTO_OLD_MAN,
    # src/data/graphics/trainers.h), the Pewter Museum fossil pictures (KantoOpenMuseumFossilPic, the palette is the picture's
    # own) and the S.S. ANNE's wake and smoke (KantoDoSSAnneDepartureCutscene, drawn with the ship's palette), src/kanto_specials.c
    [ 'graphics/trainers/back_pics/old_man_back_pic.png', 'graphics/kanto_field_specials/old_man_back_pic.png' ],
    [ 'graphics/trainers/palettes/old_man_back_pic.pal',  'graphics/kanto_field_specials/old_man_back_pic.pal' ],
    [ 'graphics/script_menu/kabutops_fossil.png',         'graphics/kanto_field_specials/museum_kabutops_fossil.png' ],
    [ 'graphics/script_menu/aerodactyl_fossil.png',       'graphics/kanto_field_specials/museum_aerodactyl_fossil.png' ],
    [ 'graphics/ss_anne/wake.png',                        'graphics/kanto_field_specials/ss_anne_wake.png' ],
    [ 'graphics/ss_anne/smoke.png',                       'graphics/kanto_field_specials/ss_anne_smoke.png' ],
    # PS-107 round 2: the Teachy TV (src/teachy_tv.c: the screen's tiles, palettes and the two tilemaps) and the POKé DUDE's
    # back picture for its demo battles (TRAINER_BACK_PIC_KANTO_POKEDUDE, src/data/graphics/trainers.h)
    [ 'graphics/teachy_tv/tiles.png',                     'graphics/kanto_field_specials/teachy_tv_tiles.png' ],
    [ 'graphics/teachy_tv/palettes.pal',                  'graphics/kanto_field_specials/teachy_tv.pal' ],
    [ 'graphics/teachy_tv/screen.bin',                    'graphics/kanto_field_specials/teachy_tv_screen.bin' ],
    [ 'graphics/teachy_tv/title.bin',                     'graphics/kanto_field_specials/teachy_tv_title.bin' ],
    [ 'graphics/trainers/back_pics/pokedude_back_pic.png', 'graphics/kanto_field_specials/pokedude_back_pic.png' ],
    [ 'graphics/trainers/palettes/pokedude_back_pic.pal',  'graphics/kanto_field_specials/pokedude_back_pic.pal' ],
    # PS-114: the picture of an unidentified Pokemon Tower GHOST (src/battle_gfx_sfx_util.c DecompressGhostFrontPic; the palette
    # is the picture's own)
    [ 'graphics/pokemon/ghost/front.png',                 'graphics/kanto_field_specials/ghost_front.png' ],
    # PS-115: FireRed's credits (src/kanto_credits.c): the four Pokémon scenes (the two larger pictures each, the Poké Ball
    # background and its palettes, the white circle), the player / rival running pictures and their ground strips, the
    # copyright and THE END pictures. Under graphics/kanto_credits so they don't clash with Emerald's graphics/credits.
    (map { [ "graphics/credits/$_", "graphics/kanto_credits/$_" ] }
        qw(charizard_1.png charizard_2.png venusaur_1.png venusaur_2.png blastoise_1.png blastoise_2.png pikachu_1.png pikachu_2.png
           pokeball.png pokeball.bin pokeball_charizard.pal pokeball_venusaur.pal pokeball_blastoise.pal pokeball_pikachu.pal
           white_circle.png white_circle.pal white_circle.bin player_male.png player_female.png rival.png
           ground_grass.png ground_dirt.png ground_city.png copyright.png copyright.bin the_end.png the_end.bin)),
    # PS-116: Red's and Leaf's heads on the Fly / PokeNav map of a game started in Kanto (RegionPlayerLook.mapIcon*, src/region_map.c)
    [ 'graphics/region_map/player_icon_red.png',          'graphics/kanto_field_specials/map_icon_red.png' ],
    [ 'graphics/region_map/player_icon_red.pal',          'graphics/kanto_field_specials/map_icon_red.pal' ],
    [ 'graphics/region_map/player_icon_leaf.png',         'graphics/kanto_field_specials/map_icon_leaf.png' ],
    [ 'graphics/region_map/player_icon_leaf.pal',         'graphics/kanto_field_specials/map_icon_leaf.pal' ],
);

# PS-107 round 2: pokefirered sprites the engine uses although no imported map does (the Teachy TV's POKé DUDE walks on its
# screen: src/teachy_tv.c). They get OBJ_EVENT_GFX_KANTO_* ids like the maps' sprites (kanto_sprites.tsv, append-only).
# PS-116: Red's and Leaf's sprites (pokefirered's GREEN_* are Leaf's) for the player of a game started in Kanto
# (RegionInfo.playerLook, src/region.c) and the Acro Bike variants of their bike (%SPRITE_VARIANTS).
my @ENGINE_SPRITES = ('OBJ_EVENT_GFX_TEACHY_TV_HOST',
    map { ("OBJ_EVENT_GFX_${_}_NORMAL", "OBJ_EVENT_GFX_${_}_BIKE", "OBJ_EVENT_GFX_${_}_SURF", "OBJ_EVENT_GFX_${_}_FIELD_MOVE", "OBJ_EVENT_GFX_${_}_FISH") } qw(RED GREEN));
sub use_engine_sprites
{
    translate_gfx($_, 'engine sprite (KantoEvents.pm @ENGINE_SPRITES)') for @ENGINE_SPRITES;
    for my $v (sort keys %SPRITE_VARIANTS) # PS-116
    {
        translate_gfx($SPRITE_VARIANTS{$v}{from}, "sprite variant $v (KantoEvents.pm %SPRITE_VARIANTS)");
        $spritesUsed{$v} = $SPRITE_VARIANTS{$v}{from};
    }
}

# PS-107 round 2: the Teachy TV's texts, pokefirered's src/data/text/teachy_tv.h (the program list and the POKé DUDE's
# show) and data/text/pokedude.inc (his lines in the demo battles), as C strings in src/data/kanto_teachy_tv_text.h for
# src/teachy_tv.c and src/battle_pokedude.c: gX -> gKantoX, Pokedude_Text_X -> gKantoPokedude_Text_X.
sub finish_teachy_tv_text
{
    my @out;
    my $h = "$frlg/src/data/text/teachy_tv.h";
    my $inc = "$frlg/data/text/pokedude.inc";
    unless (-f $h && -f $inc) { err("pokefirered src/data/text/teachy_tv.h or data/text/pokedude.inc is missing"); return }
    my $text = slurp($h);
    my $n = 0;
    while ($text =~ /const\s+u8\s+(g\w+)\[\]\s*=\s*_\(((?:\s*"(?:[^"\\]|\\.)*")+)\s*\);/g)
    {
        my ($sym, $body) = ($1, $2);
        my $s = join('', $body =~ /"((?:[^"\\]|\\.)*)"/g);
        (my $ours = $sym) =~ s/^g/g${PFX}/;
        push @out, "const u8 ${ours}[] = _(\"" . translate_string($s, "teachy_tv.h $sym") . "\"); // pokefirered $sym";
        $n++;
    }
    err("pokefirered src/data/text/teachy_tv.h: no strings found") unless $n;
    my $asm = slurp($inc);
    $n = 0;
    while ($asm =~ /^(\w+)::\s*\n((?:\s*\.string\s+"(?:[^"\\]|\\.)*"\s*\n?)+)/mg)
    {
        my ($label, $body) = ($1, $2);
        my $s = join('', $body =~ /\.string\s+"((?:[^"\\]|\\.)*)"/g);
        $s =~ s/\$$//;
        push @out, "const u8 g${PFX}${label}[] = _(\"" . translate_string($s, "pokedude.inc $label") . "\"); // pokefirered $label";
        $n++;
    }
    err("pokefirered data/text/pokedude.inc: no strings found") unless $n;
    $C{queue_write}->("$repo/src/data/kanto_teachy_tv_text.h",
        "// PS-107: generated by tools/kanto_import/kanto_import.pl --events from pokefirered's src/data/text/teachy_tv.h and\n"
      . "// data/text/pokedude.inc (the Teachy TV and the POKé DUDE's demo battles). Included by src/teachy_tv.c. Do not edit.\n"
      . join("\n", @out) . "\n");
}
# PS-115: FireRed's credits texts, pokefirered's src/strings.c (the "Pokémon FireRed Version Staff" title and every
# gCreditsString_*), as C strings in src/data/kanto_credits_text.h for src/kanto_credits.c: gX -> gKantoX. The staff
# names are FireRed's own, unchanged.
sub finish_credits_text
{
    my @out;
    my $c = "$frlg/src/strings.c";
    unless (-f $c) { err("pokefirered src/strings.c is missing"); return }
    my $text = slurp($c);
    my $n = 0;
    while ($text =~ /^(?:ALIGNED\(\d+\)\s+)?const\s+u8\s+(gString_PokemonFireRed_Staff|gCreditsString_\w+)\[\]\s*=\s*_\(((?:\s*"(?:[^"\\]|\\.)*")+)\s*\);/mg)
    {
        my ($sym, $body) = ($1, $2);
        my $s = join('', $body =~ /"((?:[^"\\]|\\.)*)"/g);
        (my $ours = $sym) =~ s/^g/g${PFX}/;
        push @out, "const u8 ${ours}[] = _(\"" . translate_string($s, "strings.c $sym") . "\"); // pokefirered $sym";
        $n++;
    }
    err("pokefirered src/strings.c: no credits strings found") unless $n;
    $C{queue_write}->("$repo/src/data/kanto_credits_text.h",
        "// PS-115: generated by tools/kanto_import/kanto_import.pl --events from pokefirered's src/strings.c (FireRed's\n"
      . "// credits: the title and the staff pages). Included by src/kanto_credits.c. Do not edit.\n"
      . join("\n", @out) . "\n");
}
sub finish_engine_graphics
{
    for my $f (@ENGINE_GRAPHICS)
    {
        my $src = "$frlg/$f->[0]";
        unless (-f $src) { err("pokefirered $f->[0] is missing"); next }
        if ($f->[0] =~ /\.pal$/) { my $text = slurp($src); $text =~ s/\n/\r\n/g; $C{queue_write}->("$repo/$f->[1]", $text) } # JASC-PAL files are CRLF in both repositories
        else { $C{queue_write}->("$repo/$f->[1]", slurp_raw($src)) }
    }
}

1;
