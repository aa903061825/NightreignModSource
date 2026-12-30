using System.Text.RegularExpressions;

namespace EldenNR.ContentMerge;

public sealed partial class Engine
{
    // Replace origin[From..To] with Lines. Edits of one list are ordered and never touch each other.
    sealed record Edit(int From,int To,string[] Lines);
    sealed record Hunk(int Line,string Header,string[] Old,List<Edit> Edits);
    static List<Hunk> ParseDiff(string path)
    {
        string text=Utf8.GetString(File.ReadAllBytes(path)).Replace("\r\n","\n");
        Check(text.EndsWith('\n'),"Unterminated unified diff");
        var lines=text[..^1].Split('\n');
        int i=0;
        if(lines.Length>1 && lines[0].StartsWith("diff --git ",StringComparison.Ordinal)) i++;
        if(i<lines.Length && lines[i].StartsWith("index ",StringComparison.Ordinal)) i++;
        Check(i+2<lines.Length && lines[i].StartsWith("--- ",StringComparison.Ordinal) &&
            lines[i+1].StartsWith("+++ ",StringComparison.Ordinal),"Expected unified diff");
        i+=2;
        var hunks=new List<Hunk>();
        int end=0,delta=0;
        while(i<lines.Length)
        {
            string header=lines[i++];
            Match m=Regex.Match(header,@"^@@ -(\d+)(?:,(\d+))? \+(\d+)(?:,(\d+))? @@");
            Check(m.Success,"Invalid hunk header at patch line "+i);
            int Number(int g)=>m.Groups[g].Success?int.Parse(m.Groups[g].Value):1;
            int at=Number(1)-1,after=Number(3)-1,count=0;
            var old=new List<string>(); var edits=new List<Edit>(); var add=new List<string>();
            int from=-1;
            void Flush() { if(from>=0) edits.Add(new(from,at+old.Count,[.. add])); from=-1; add.Clear(); }
            while(i<lines.Length && !lines[i].StartsWith("@@",StringComparison.Ordinal))
            {
                var line=lines[i++];
                Check(line.Length>0 && line[0] is ' ' or '-' or '+',"Unexpected patch line "+i);
                if(line[0]==' ') Flush(); else if(from<0) from=at+old.Count;
                if(line[0]=='+') add.Add(line[1..]); else old.Add(line[1..]);
                if(line[0]!='-') count++;
            }
            Flush();
            Check(old.Count>0 && edits.Count>0 && old.Count==Number(2) && count==Number(4) &&
                at>=end && after==checked(at+delta),"Invalid/overlapping hunk "+header);
            end=checked(at+old.Count); delta+=count-old.Count;
            hunks.Add(new(at,header,[.. old],edits));
        }
        return hunks;
    }
    static string[] Split(string text) => text.Replace("\r\n","\n").Split('\n');

    // The pack carries the script it was written against, so only lines both sides really changed can clash.
    // Edits of ours next to, or in the context of, an author hunk do not matter.
    static void Script(Work w,string input,string? dest)
    {
        var hunks=ParseDiff(w.Input("c0000.hks.patch"));
        string[] live=Split(Utf8.GetString(File.ReadAllBytes(input)));
        string[] origin=Split(w.Guard("c0000.hks",()=>string.Join('\n',live)));
        var edits=new List<Edit>();
        foreach(var h in hunks)
        {
            w.Unit=h.Header;
            Check(h.Line+h.Old.Length<=origin.Length && origin.AsSpan(h.Line,h.Old.Length).SequenceEqual(h.Old),
                "Original context missing on authoring base");
            edits.AddRange(h.Edits); w.Add("hunks");
        }
        w.Unit="";
        if(w.Capture) return;
        var merged=Merge3(w,"",origin,live,edits);
        if(dest==null || merged==null) return;
        // Two valid scripts can still combine into one the game can't load, and then every animation is gone.
        if(Shape(live)==null && Shape(merged) is {} broken) { w.Fail(broken,"Merged script is not valid"); return; }
        var bytes=Utf8.GetBytes(string.Join('\n',merged));
        Save(dest,bytes);
        Check(File.ReadAllBytes(dest).AsSpan().SequenceEqual(bytes),"Script readback");
    }

    static string[]? Merge3(Work w,string name,string[] origin,string[] live,List<Edit> author)
    {
        var ours=Diff(origin,live);
        Check(Replay(origin,0,origin.Length,ours,0,ours.Count).SequenceEqual(live),"Internal diff error");
        var output=new List<string>(live.Length+1024);
        int i=0,j=0,cursor=0,delta=0; bool clash=false;
        while(i<ours.Count || j<author.Count)
        {
            w.Token.ThrowIfCancellationRequested();
            int start=Math.Min(i<ours.Count?ours[i].From:int.MaxValue,j<author.Count?author[j].From:int.MaxValue);
            int end=start,i0=i,j0=j;
            // Touching edits belong together: their order would be a guess.
            for(bool grew=true;grew;)
            {
                grew=false;
                if(i<ours.Count && ours[i].From<=end) { end=Math.Max(end,ours[i++].To); grew=true; }
                if(j<author.Count && author[j].From<=end) { end=Math.Max(end,author[j++].To); grew=true; }
            }
            output.AddRange(origin[cursor..start]);
            var mine=Replay(origin,start,end,ours,i0,i);
            var theirs=Replay(origin,start,end,author,j0,j);
            if(j==j0 || mine.SequenceEqual(theirs)) output.AddRange(mine);
            else if(i==i0) output.AddRange(theirs);
            else
            {
                string near=mine.Concat(theirs).FirstOrDefault(x=>x.Trim().Length>0)?.Trim()??"", held=string.Join('\n',mine);
                // Placed by the author's own lines: they stay where they are when we edit something else.
                if(w.Keep($"{name}{start+1}-{end}",$"{name}{(name==""?"":" ")}line {start+delta+1}: {(near.Length>100?near[..100]:near)}",
                    "Both changed these lines",Utf8.GetBytes(held),()=>held)) output.AddRange(theirs);
                else clash=true;
            }
            delta+=mine.Length-(end-start); cursor=end;
        }
        output.AddRange(origin[cursor..]);
        return clash?null:[.. output];
    }
    // Null when blocks and brackets close and the main chunk stays within Lua's 200 locals.
    static string? Shape(string[] lines)
    {
        string t=string.Join('\n',lines); var open=new Stack<(char Kind,int Line)>();
        int line=1,locals=0,n=t.Length;
        bool Long(ref int i)   // at '[': skip [[..]] / [=[..]=]
        {
            int k=i+1; while(k<n && t[k]=='=') k++;
            if(k>=n || t[k]!='[') return false;
            int stop=t.IndexOf("]"+new string('=',k-i-1)+"]",k+1,StringComparison.Ordinal);
            stop=stop<0?n:stop+k-i+1;
            for(int q=i;q<stop;q++) if(t[q]=='\n') line++;
            i=stop; return true;
        }
        string Word(ref int i) { int from=i; while(i<n && (char.IsLetterOrDigit(t[i]) || t[i]=='_')) i++; return t[from..i]; }
        bool Close(char kind) => open.TryPop(out var top) && top.Kind==kind;
        for(int i=0;i<n;)
        {
            char c=t[i];
            if(c=='\n') { line++; i++; }
            else if(c=='-' && i+1<n && t[i+1]=='-')
            {
                i+=2;
                if(i<n && t[i]=='[' && Long(ref i)) continue;
                while(i<n && t[i]!='\n') i++;
            }
            else if(c is '"' or '\'')
            {
                for(i++;i<n && t[i]!=c;i++)
                {
                    if(t[i]=='\n') return $"line {line}: unfinished string";
                    if(t[i]=='\\' && i+1<n && t[++i]=='\n') line++;
                }
                i++;
            }
            else if(c=='[' && Long(ref i)) { }
            else if(c is '(' or '[' or '{') { open.Push((c,line)); i++; }
            else if(c is ')' or ']' or '}') { if(!Close(c==')'?'(':c==']'?'[':'{')) return $"line {line}: unmatched {c}"; i++; }
            else if(char.IsLetter(c) || c=='_')
            {
                string word=Word(ref i);
                if(word is "function" or "if" or "do") open.Push(('b',line));
                else if(word=="repeat") open.Push(('r',line));
                else if(word=="end") { if(!Close('b')) return $"line {line}: unmatched end"; }
                else if(word=="until") { if(!Close('r')) return $"line {line}: unmatched until"; }
                else if(word=="local" && open.Count==0)
                {
                    locals++;
                    int k=i; while(k<n && t[k] is ' ' or '\t') k++;
                    if(Word(ref k)!="function")
                        while(k<n) { while(k<n && t[k] is ' ' or '\t') k++; if(k>=n || t[k]!=',') break; k++; while(k<n && t[k] is ' ' or '\t') k++; Word(ref k); locals++; }
                }
            }
            else i++;
        }
        if(open.TryPeek(out var left)) return $"line {left.Line}: never closed";
        return locals>200?$"{locals} main locals, at most 200":null;
    }
    static string[] Replay(string[] origin,int start,int end,List<Edit> edits,int first,int last)
    {
        var o=new List<string>(); int cursor=start;
        for(int k=first;k<last;k++) { var e=edits[k]; o.AddRange(origin[cursor..e.From]); o.AddRange(e.Lines); cursor=e.To; }
        o.AddRange(origin[cursor..end]);
        return [.. o];
    }

    // Patience diff: lines unique on both sides anchor the match, short leftovers use plain LCS.
    // A leftover too large for LCS becomes one bigger edit, which can only cause an extra refusal.
    static List<Edit> Diff(string[] a,string[] b)
    {
        var ids=new Dictionary<string,int>(StringComparer.Ordinal);
        int[] Map(string[] s)=>Array.ConvertAll(s,x=>{ if(!ids.TryGetValue(x,out int n)) ids.Add(x,n=ids.Count); return n; });
        var x=Map(a); var y=Map(b); var keep=new List<(int A,int B)>();
        Match(x,0,x.Length,y,0,y.Length,keep);
        var edits=new List<Edit>(); int p=0,q=0;
        foreach(var (s,t) in keep.Append((x.Length,y.Length)))
        {
            if(s>p || t>q) edits.Add(new(p,s,b[q..t]));
            p=s+1; q=t+1;
        }
        return edits;
    }
    static void Match(int[] a,int a0,int a1,int[] b,int b0,int b1,List<(int,int)> keep)
    {
        while(a0<a1 && b0<b1 && a[a0]==b[b0]) keep.Add((a0++,b0++));
        int tail=0;
        while(a0<a1-tail && b0<b1-tail && a[a1-tail-1]==b[b1-tail-1]) tail++;
        a1-=tail; b1-=tail;
        if(a0<a1 && b0<b1)
        {
            var anchors=Anchors(a,a0,a1,b,b0,b1);
            if(anchors.Count>0)
            {
                foreach(var (s,t) in anchors) { Match(a,a0,s,b,b0,t,keep); keep.Add((s,t)); a0=s+1; b0=t+1; }
                Match(a,a0,a1,b,b0,b1,keep);
            }
            else if((long)(a1-a0)*(b1-b0)<=4_000_000)
            {
                int n=a1-a0,m=b1-b0; var len=new int[n+1,m+1];
                for(int i=n-1;i>=0;i--) for(int j=m-1;j>=0;j--)
                    len[i,j]=a[a0+i]==b[b0+j]?len[i+1,j+1]+1:Math.Max(len[i+1,j],len[i,j+1]);
                for(int i=0,j=0;i<n && j<m;)
                    if(a[a0+i]==b[b0+j]) keep.Add((a0+i++,b0+j++));
                    else if(len[i+1,j]>=len[i,j+1]) i++; else j++;
            }
        }
        for(int k=0;k<tail;k++) keep.Add((a1+k,b1+k));
    }
    static List<(int A,int B)> Anchors(int[] a,int a0,int a1,int[] b,int b0,int b1)
    {
        var seen=new Dictionary<int,(int CountA,int A,int CountB,int B)>();
        for(int i=a0;i<a1;i++) { var v=seen.GetValueOrDefault(a[i]); seen[a[i]]=(v.CountA+1,i,v.CountB,v.B); }
        for(int j=b0;j<b1;j++) if(seen.TryGetValue(b[j],out var v)) seen[b[j]]=(v.CountA,v.A,v.CountB+1,j);
        var both=seen.Values.Where(v=>v.CountA==1 && v.CountB==1).Select(v=>(v.A,v.B)).OrderBy(v=>v.A).ToArray();
        // Longest increasing run of positions in b.
        var top=new List<int>(); var back=new int[both.Length];
        for(int i=0;i<both.Length;i++)
        {
            int lo=0,hi=top.Count;
            while(lo<hi) { int mid=(lo+hi)/2; if(both[top[mid]].B<both[i].B) lo=mid+1; else hi=mid; }
            back[i]=lo==0?-1:top[lo-1];
            if(lo==top.Count) top.Add(i); else top[lo]=i;
        }
        var result=new List<(int,int)>();
        for(int i=top.Count==0?-1:top[^1];i>=0;i=back[i]) result.Add(both[i]);
        result.Reverse();
        return result;
    }
}
