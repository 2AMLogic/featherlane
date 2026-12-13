import java.io.*;
import java.util.*;

public class WireMover {
	protected WireMover() {}
	
	public static void main(String[] args) {
		try {
			BufferedReader br = new BufferedReader(new FileReader(new File(args[0])));
			BufferedWriter bw = new BufferedWriter(new FileWriter(new File(args[1])));
			List<String> wireLines = new ArrayList<String>();
			List<String> otherLines = new ArrayList<String>();
			while(true) {
				String s = br.readLine();
				if(s == null) break;
				if(s.contains("wire")) wireLines.add(s);
				else otherLines.add(s);
			}
			boolean dumped = false;
			for(int i = 0; i < otherLines.size(); i++) {
				String s = otherLines.get(i);
				bw.write(s);
				bw.newLine();
				if(!dumped && s.startsWith(");")) {
					dumped = true;
					for(int j = 0; j < wireLines.size(); j++) {
						bw.write(wireLines.get(j));
						bw.newLine();
					}
				}
			}
			br.close();
			bw.close();
		}catch(Exception e) {
			e.printStackTrace();
			System.exit(1);
		}
	}
}
