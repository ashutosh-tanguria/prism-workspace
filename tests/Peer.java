import io.prism.pocket.Direct;
import java.io.*;
import kotlin.Unit;
class Peer {
 public static void main(String[] args) throws Exception{
  var code=new BufferedReader(new InputStreamReader(System.in)).readLine();
  var file=new File(args[1]);
  new Direct().join(code,file,args[0].equals("send"),file.getName(),file.length(),
   ()->{try{return new FileInputStream(file);}catch(Exception e){throw new RuntimeException(e);}},
   s->{if(s.startsWith("Compare")) System.out.println(s.split(" on")[0]);return Unit.INSTANCE;});
 }
}
