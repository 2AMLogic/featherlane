import java.io.*;

public class ToVerilogHex {
	public static void main(String[] args) {
		try {
			if(args.length < 2) {
				System.out.println("ToVerilogHex [infile] [outfile]");
				System.exit(1);
			}
			byte[] image = new byte[10240];
			FileInputStream fis = new FileInputStream(new File(args[0]));
			BufferedWriter bw = new BufferedWriter(new FileWriter(new File(args[1])));
			int limit = fis.read(image);
			System.out.println(limit);
			fis.close();
			bw.write("`default_nettype none");
			bw.newLine();
			bw.newLine();
			bw.write("module code(");
			bw.newLine();
			bw.write("input [7:0] address,");
			bw.newLine();
			bw.write("output [15:0] data");
			bw.newLine();
			bw.write(");");
			bw.newLine();
			bw.newLine();
			bw.write("reg [15:0] rom;");
			bw.newLine();
			bw.write("assign data = rom;");
			bw.newLine();
			bw.write("always @(*) begin");
			bw.newLine();
			bw.write("\tcase(address)");
			bw.newLine();
			bw.write("\t\tdefault: rom = 16'hxxxx;");
			bw.newLine();
			int address = 0;
			for(int i = 0; i < image.length; i+=4) {
				if(i > limit) break;
				bw.write(String.format("\t\t%d: rom = 16'h%02x%02x;", address, image[i + 1] & 0xFF, image[i] & 0xFF));
				address++;
				bw.newLine();
				bw.write(String.format("\t\t%d: rom = 16'h%02x%02x;", address, image[i + 3] & 0xFF, image[i + 2] & 0xFF));
				address++;
				bw.newLine();
			}
			bw.write("\tendcase");
			bw.newLine();
			bw.write("end");
			bw.newLine();
			bw.newLine();
			bw.write("endmodule");
			bw.newLine();
			bw.close();
		}catch(Exception e) {
			e.printStackTrace();
			System.exit(1);
		}
	}
}
