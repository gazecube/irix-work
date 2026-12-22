echo "hello from `echo bourne`"
x=5; y=`expr $x + 2`; echo "sum $y"
for i in a b c; do case $i in b) echo "found $i";; *) :;; esac; done
f() { echo "function $1"; return 3; }; f arg; echo "rc $?"
echo one two three | while read p q; do echo "p=$p q=$q"; done
if [ -d /usr -a ! -f /nope ]; then echo "test ok"; fi
cat <<E
here $x
E
(exit 4); echo "sub $?"; set -- 1 2 3; echo $# ${4-none}; trap 'echo bye' 0
big=; n=0; while [ $n -lt 300 ]; do big="$big xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"; n=`expr $n + 1`; done; echo "$big" | wc -c
echo ~ ^ not special here; type cd; nosuchcommand; echo "rc $?"
