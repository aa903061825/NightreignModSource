using System.Numerics;

// Exact source-triangle correspondence for authoring a split subset. Candidate
// vertices are never nearest-point projected. Every native triangle must match
// a complete source triangle within the existing encoded-UV precision gate.
// Where duplicated UV islands exist, every match must imply identical attributes.
public static class SourceAttributeSubset {
 public static (int[] Map,float Error) Match(Vector2[] nativeUv,int[] nativeIndices,float[] uv,float[] uv1,float[] color,int[] indices,float[] scale,float[] offset,float tolerance,Vector3[]? nativeReference=null,Vector3[]? sourceReference=null,float positionTolerance=0){
  if(!(tolerance>0&&tolerance<=1f/1024)||nativeIndices.Length%3!=0||indices.Length%3!=0)throw new InvalidDataException("Bounded complete triangle lists required");
  int count=uv.Length/2;
  if(nativeReference is not null && (nativeReference.Length!=nativeUv.Length||sourceReference is null||sourceReference.Length!=count||positionTolerance<=0||positionTolerance>.02f))throw new InvalidDataException("Bounded source geometry gate required");
  if(uv.Length!=count*2||uv1.Length!=count*2||color.Length!=count*4||indices.Any(i=>i<0||i>=count)||nativeIndices.Any(i=>i<0||i>=nativeUv.Length))throw new InvalidDataException("Attribute/index bounds differ");
  var source=Enumerable.Range(0,count).Select(i=>new Vector2(uv[2*i]*scale[0]+offset[0],uv[2*i+1]*scale[1]+offset[1])).ToArray();
  var buckets=new Dictionary<(int,int),List<(int,int)>>();
  (int,int) Cell(Vector2 v)=>((int)MathF.Floor(v.X/tolerance),(int)MathF.Floor(v.Y/tolerance));
  for(int t=0;t<indices.Length;t+=3)for(int corner=0;corner<3;corner++){
   var key=Cell(source[indices[t+corner]]);if(!buckets.TryGetValue(key,out var list))buckets[key]=list=[];list.Add((t,corner));
  }
  // Attribute identities, not arbitrary vertex IDs, are propagated over the
  // entire connected native triangle graph before selecting any UV candidate.
  var identities=new Dictionary<string,int>();var attr=new int[count];
  for(int i=0;i<count;i++){
   string key=string.Join(",",color.AsSpan(i*4,4).ToArray().Concat(uv1.AsSpan(i*2,2).ToArray()).Select(BitConverter.SingleToInt32Bits));
   if(!identities.TryGetValue(key,out int id)){id=identities.Count;identities[key]=id;}attr[i]=id;
  }
  var options=new List<int[]>[nativeIndices.Length/3];float error=0;
  for(int t=0;t<nativeIndices.Length;t+=3){
   var candidates=new Dictionary<string,int[]>();var key=Cell(nativeUv[nativeIndices[t]]);
   for(int x=-1;x<=1;x++)for(int y=-1;y<=1;y++){
    if(!buckets.TryGetValue((key.Item1+x,key.Item2+y),out var list))continue;
    foreach(var (triangle,start) in list)foreach(int direction in new[]{-1,1}){
     int[] match=new int[4];match[3]=direction;float e=0;
     for(int c=0;c<3;c++){
      int si=indices[triangle+(start+direction*c+6)%3],ni=nativeIndices[t+c];match[c]=si;
      var delta=Vector2.Abs(nativeUv[ni]-source[si]);e=Math.Max(e,Math.Max(delta.X,delta.Y));
      if(nativeReference is not null && Vector3.Distance(nativeReference[ni],sourceReference![si])>positionTolerance)e=float.PositiveInfinity;
     }
     if(e<=tolerance){candidates.TryAdd(string.Join(",",match.Take(3).Select(i=>attr[i]))+":"+direction,match);error=Math.Max(error,e);}
    }
   }
   if(candidates.Count==0)throw new InvalidDataException("No complete original triangle match at native triangle "+t/3);
   options[t/3]=candidates.Values.ToList();
  }
  if(nativeReference is not null){
   var directions=new HashSet<int>{-1,1};foreach(var candidate in options)directions.IntersectWith(candidate.Select(m=>m[3]));
   // Duplicate two-sided triangles may admit both windings with identical
   // attributes. Only prune a proven common winding; never choose a side.
   // The graph below still requires one color/UV1 identity per native vertex.
   if(directions.Count==1){
    int winding=directions.Single();foreach(var candidate in options)candidate.RemoveAll(m=>m[3]!=winding);
   }
  }
  HashSet<int>?[] allowed=new HashSet<int>?[nativeUv.Length];
  bool changed=true;int rounds=0;
  while(changed){
   if(++rounds>nativeIndices.Length)throw new InvalidDataException("Attribute consistency did not converge");
   changed=false;Array.Clear(allowed);
   for(int t=0;t<options.Length;t++)for(int c=0;c<3;c++){
    int vertex=nativeIndices[t*3+c];var local=options[t].Select(m=>attr[m[c]]).ToHashSet();
    if(allowed[vertex]is null)allowed[vertex]=local;else allowed[vertex]!.IntersectWith(local);
    if(allowed[vertex]!.Count==0)throw new InvalidDataException("Adjacent source triangles contradict at native vertex "+vertex);
   }
   for(int t=0;t<options.Length;t++){
    int n=options[t].RemoveAll(m=>Enumerable.Range(0,3).Any(c=>!allowed[nativeIndices[t*3+c]]!.Contains(attr[m[c]])));
    if(options[t].Count==0)throw new InvalidDataException("No globally consistent source triangle remains");changed|=n>0;
   }
  }
  var unresolved=Enumerable.Range(0,allowed.Length).Where(i=>allowed[i]is null||allowed[i]!.Count!=1).ToArray();
  if(unresolved.Length>0)throw new InvalidDataException("Original triangle constraints leave "+unresolved.Length+" attribute-ambiguous vertices; no arbitrary mapping admitted: "+string.Join("; ",unresolved.Take(10).Select(v=>v+"="+string.Join("|",allowed[v]!.Select(id=>identities.First(pair=>pair.Value==id).Key)))));
  var map=Enumerable.Repeat(-1,nativeUv.Length).ToArray();error=0;
  for(int t=0;t<options.Length;t++)for(int c=0;c<3;c++){
   int vertex=nativeIndices[t*3+c],si=options[t][0][c];map[vertex]=si;
   var delta=Vector2.Abs(nativeUv[vertex]-source[si]);error=Math.Max(error,Math.Max(delta.X,delta.Y));
  }
  return(map,error);
 }
 public static int SelfTest(){
  float[] uv=[0,0,1,0,0,1,1,1],uv1=[.1f,.2f,.3f,.4f,.5f,.6f,.7f,.8f],colors=Enumerable.Range(0,16).Select(i=>i/16f).ToArray();
  Vector2[] native=[new(1,0),new(0,0),new(1,1)];int[] indices=[0,1,2,1,3,2];
  var m=Match(native,[0,1,2],uv,uv1,colors,indices,[1,-1],[0,1],.0001f);
  if(!m.Map.SequenceEqual(new[]{3,2,1})||m.Error!=0)throw new Exception("Subset reflection/corner mapping regression");
  bool reject=false;try{Match([new(.2f,.2f),new(.3f,.2f),new(.2f,.3f)],[0,1,2],uv,uv1,colors,indices,[1,1],[0,0],.0001f);}catch(InvalidDataException){reject=true;}
  if(!reject)throw new Exception("Nearest-triangle fallback was wrongly admitted");
  float[] duplicated=uv.Concat(uv).ToArray(),duplicateUv=uv1.Concat(uv1.Select(v=>v+.1f)).ToArray(),duplicateColor=colors.Concat(colors).ToArray();
  reject=false;try{Match(native,[0,1,2],duplicated,duplicateUv,duplicateColor,indices.Concat(indices.Select(i=>i+4)).ToArray(),[1,-1],[0,1],.0001f);}catch(InvalidDataException){reject=true;}
  if(!reject)throw new Exception("Conflicting UV islands were silently assigned");
  Vector2[] flat=[new(0,0),new(1,0),new(0,1)];
  Vector3[] original=[new(0,0,0),new(1,0,0),new(0,1,0),new(1,1,0)];
  var doubleSided=Match(flat,[0,1,2],uv,uv1,colors,[0,1,2,0,2,1],[1,1],[0,0],.0001f,original.Take(3).ToArray(),original,.001f);
  if(!doubleSided.Map.SequenceEqual(new[]{0,1,2}))throw new Exception("Equivalent two-sided source attributes were rejected");
  reject=false;try{Match(flat,[0,1,2],duplicated,duplicateUv,duplicateColor,[0,1,2,4,6,5],[1,1],[0,0],.0001f,original.Take(3).ToArray(),original.Concat(original).ToArray(),.001f);}catch(InvalidDataException){reject=true;}
  if(!reject)throw new Exception("Ambiguous two-sided source attributes were assigned without evidence");
  Console.WriteLine("SOURCE_TRIANGLE_SUBSET_SELFTEST_PASS 5");return 0;
 }
}
